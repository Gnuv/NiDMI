#include "SharedClock.h"
#include <atomic>
#include <math.h>
#include <string.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "lwip/netif.h"

/* See SharedClock.h. Three parts, each alone on its data:
 *   - lwIP's thread writes the ring (onRecv), and only that;
 *   - the loop reads the ring and owns the estimator (service);
 *   - anyone reads the published mapping and timeline, under a short spinlock. */
namespace SharedClock {
namespace {

constexpr size_t BEACON_SIZE = 56;
constexpr uint8_t VERSION = 1;
constexpr uint32_t RING = 32;          // 3 s of beacons at 10 Hz
constexpr int MAX_BUCKETS = 32;        // the fit looks at the last 32 seconds
constexpr int LOCK_BUCKETS = 4;        // locked after 4 seconds heard
constexpr int64_t SILENT_US = 2000000; // no beacon for 2 s: holdover
constexpr int64_t OTHER_MASTER_US = 3000000;  // another session is followed after 3 s of silence

struct Sample {
    int64_t  local;     // when it arrived, local time
    int64_t  master;    // when it left, master time
    uint32_t session, seq;
    uint32_t leadUs;
    uint8_t  flags, num, den, nextNum, nextDen;
    int64_t  bar0, next;
    float    beat, nextBeat;
};

Sample* g_ring = nullptr;              // PSRAM
std::atomic<uint32_t> g_head{0};       // written by lwIP's thread
uint32_t g_tail = 0;                   // the loop's
udp_pcb* g_pcb = nullptr;
bool g_opening = false;                // asked of lwIP's thread

/* ── lwIP's thread ───────────────────────────────────────────────────────── */
void onRecv(void*, udp_pcb*, pbuf* p, const ip_addr_t*, u16_t) {
    const int64_t t = esp_timer_get_time();   // first: the arrival is the measure
    uint8_t b[BEACON_SIZE];
    if (g_ring && p->tot_len >= BEACON_SIZE && pbuf_copy_partial(p, b, BEACON_SIZE, 0) == BEACON_SIZE &&
        memcmp(b, "NCLK", 4) == 0 && b[4] == VERSION) {
        const uint32_t h = g_head.load(std::memory_order_relaxed);
        Sample& s = g_ring[h % RING];
        uint16_t lead16;
        s.local = t;
        s.flags = b[5];
        memcpy(&lead16, b + 6, 2);   s.leadUs = (uint32_t)lead16 * 16u;
        memcpy(&s.session, b + 8, 4);
        memcpy(&s.seq, b + 12, 4);
        memcpy(&s.master, b + 16, 8);
        memcpy(&s.bar0, b + 24, 8);
        memcpy(&s.beat, b + 32, 4);
        s.num = b[36]; s.den = b[37];
        memcpy(&s.next, b + 40, 8);
        memcpy(&s.nextBeat, b + 48, 4);
        s.nextNum = b[52]; s.nextDen = b[53];
        g_head.store(h + 1, std::memory_order_release);
    }
    pbuf_free(p);
}

void openPcb(void*) {
    g_pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (!g_pcb) { Serial.println("[sync] pas de socket UDP : la carte ne suivra pas de maitre"); return; }
    ip_set_option(g_pcb, SOF_BROADCAST);
    if (udp_bind(g_pcb, IP_ANY_TYPE, PORT) != ERR_OK) {
        Serial.printf("[sync] port %u occupe : la carte ne suivra pas de maitre\n", (unsigned)PORT);
        udp_remove(g_pcb); g_pcb = nullptr; return;
    }
    udp_recv(g_pcb, onRecv, nullptr);
}

/* ── The loop's estimator ────────────────────────────────────────────────── */
struct Bucket { int64_t t, off; };
Bucket*  g_buckets = nullptr;          // PSRAM
int      g_nBuckets = 0, g_firstBucket = 0;
int64_t  g_curSec = -1, g_curMinOff = 0, g_curMinT = 0, g_curMaxOff = 0;
uint32_t g_curCount = 0;
uint32_t g_session = 0, g_lastSeq = 0;
bool     g_hasSession = false, g_everLocked = false;
int64_t  g_lastLocal = 0;
uint32_t g_received = 0, g_lost = 0;
int64_t  g_spreadUs = 0;
double   g_residualUs = 0.0;

/* ── Published (spinlock) ────────────────────────────────────────────────── */
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
struct Mapping { bool valid; int64_t tref, a; double ppm; uint32_t leadUs; };
Mapping  g_map = { false, 0, 0, 0.0, 0 };
Timeline g_timeline;
State    g_state = State::None;

void resetSession(uint32_t session) {
    g_session = session; g_hasSession = true; g_lastSeq = 0;
    g_nBuckets = 0; g_firstBucket = 0; g_curSec = -1; g_curCount = 0;
    g_everLocked = false;
    portENTER_CRITICAL(&g_mux);
    g_map.valid = false; g_state = State::Locking;
    portEXIT_CRITICAL(&g_mux);
}

Bucket& bucketAt(int i) { return g_buckets[(g_firstBucket + i) % MAX_BUCKETS]; }

void pushBucket(int64_t t, int64_t off) {
    if (g_nBuckets < MAX_BUCKETS) { g_buckets[(g_firstBucket + g_nBuckets) % MAX_BUCKETS] = { t, off }; g_nBuckets++; }
    else { g_buckets[g_firstBucket] = { t, off }; g_firstBucket = (g_firstBucket + 1) % MAX_BUCKETS; }
}

/* A line through the buckets' minima: offset = a + ppm·(t − tref)/1e6. With fewer than four, the
 * slope stays the last one (0 at first). The buckets above the line (a second where every beacon
 * was late — the router's queue, a retry) are dropped and the line fitted again: only the lower
 * envelope says the path's true delay. */
void fit() {
    const int n = g_nBuckets;
    if (n == 0) return;
    const int64_t tref = bucketAt(n - 1).t, oref = bucketAt(n - 1).off;
    bool keep[MAX_BUCKETS];
    for (int i = 0; i < n; i++) keep[i] = true;
    double ppm = g_map.ppm, a = 0.0;
    for (int pass = 0; pass < 2; pass++) {
        double sx = 0, sy = 0, sxx = 0, sxy = 0; int k = 0;
        for (int i = 0; i < n; i++) if (keep[i]) {
            const double x = (double)(bucketAt(i).t - tref) / 1e6, y = (double)(bucketAt(i).off - oref);
            sx += x; sy += y; sxx += x * x; sxy += x * y; k++;
        }
        if (k == 0) return;
        const double den = k * sxx - sx * sx;
        if (k >= LOCK_BUCKETS && den > 1e-9) { ppm = (k * sxy - sx * sy) / den; a = (sy - ppm * sx) / k; }
        else a = (sy - ppm * sx) / k;
        if (pass == 1) {
            double ss = 0; int m = 0;
            for (int i = 0; i < n; i++) if (keep[i]) {
                const double x = (double)(bucketAt(i).t - tref) / 1e6, r = (double)(bucketAt(i).off - oref) - (a + ppm * x);
                ss += r * r; m++;
            }
            g_residualUs = m ? sqrt(ss / m) : 0.0;
            break;
        }
        for (int i = 0; i < n; i++) {
            const double x = (double)(bucketAt(i).t - tref) / 1e6, r = (double)(bucketAt(i).off - oref) - (a + ppm * x);
            if (r > 300.0) keep[i] = false;
        }
    }
    portENTER_CRITICAL(&g_mux);
    g_map.valid = true; g_map.tref = tref; g_map.a = oref + (int64_t)llround(a); g_map.ppm = ppm;
    if (n >= LOCK_BUCKETS) g_state = State::Locked;
    portEXIT_CRITICAL(&g_mux);
    if (n >= LOCK_BUCKETS && !g_everLocked) {
        g_everLocked = true;
        Serial.printf("[sync] calee sur le maitre (session %08x) : derive %.1f ppm, residu %.0f us\n",
                      (unsigned)g_session, ppm, g_residualUs);
    }
}

void take(const Sample& s) {
    if (!g_hasSession || (s.session != g_session && s.local - g_lastLocal > OTHER_MASTER_US)) {
        if (g_hasSession) Serial.printf("[sync] un autre maitre (session %08x) : la carte repart de zero\n", (unsigned)s.session);
        resetSession(s.session);
    }
    if (s.session != g_session) return;   // a second master: ignored while the first speaks
    g_received++;
    if (g_lastSeq && s.seq > g_lastSeq && s.seq - g_lastSeq < 10000) g_lost += s.seq - g_lastSeq - 1;
    g_lastSeq = s.seq;
    g_lastLocal = s.local;

    const int64_t off = s.local - s.master;
    const int64_t sec = s.local / 1000000;
    if (sec != g_curSec) {
        if (g_curCount) { pushBucket(g_curMinT, g_curMinOff); g_spreadUs = g_curMaxOff - g_curMinOff; fit(); }
        g_curSec = sec; g_curCount = 0;
    }
    if (!g_curCount || off < g_curMinOff) { g_curMinOff = off; g_curMinT = s.local; }
    if (!g_curCount || off > g_curMaxOff) g_curMaxOff = off;
    g_curCount++;

    Timeline tl;
    tl.on = s.flags & 1; tl.plays = s.flags & 4; tl.bar0Us = s.bar0; tl.beatUs = s.beat; tl.num = s.num; tl.den = s.den;
    tl.hasNext = s.flags & 2; tl.nextUs = s.next; tl.nextBeatUs = s.nextBeat; tl.nextNum = s.nextNum; tl.nextDen = s.nextDen;
    portENTER_CRITICAL(&g_mux);
    g_timeline = tl; g_map.leadUs = s.leadUs;
    portEXIT_CRITICAL(&g_mux);
}

int64_t offsetAt(const Mapping& m, int64_t local) {
    return m.a + (int64_t)llround(m.ppm * (double)(local - m.tref) / 1e6) - (int64_t)m.leadUs;
}

const char* stateName(State s) {
    switch (s) { case State::Locking: return "locking"; case State::Locked: return "locked";
                 case State::Holdover: return "holdover"; default: return "none"; }
}

}  // namespace

bool begin() {
    if (g_pcb || g_opening) return true;
    /* No interface yet (an autonomous instrument, no cable): lwIP's thread may not even run, and
     * tcpip_callback() would assert on its mailbox. Asked again later. */
    if (!netif_list) return false;
    if (!g_ring) g_ring = (Sample*)heap_caps_calloc(RING, sizeof(Sample), MALLOC_CAP_SPIRAM);
    if (!g_buckets) g_buckets = (Bucket*)heap_caps_calloc(MAX_BUCKETS, sizeof(Bucket), MALLOC_CAP_SPIRAM);
    if (!g_ring || !g_buckets) { Serial.println("[sync] pas de PSRAM : la carte ne suivra pas de maitre"); return true; }
    g_opening = tcpip_callback(openPcb, nullptr) == ERR_OK;
    return g_opening;
}

void service() {
    if (!g_ring) return;
    const uint32_t head = g_head.load(std::memory_order_acquire);
    if (head - g_tail > RING) g_tail = head - RING;   // the loop fell 3 s behind: the oldest are gone
    while (g_tail != head) {
        const Sample s = g_ring[g_tail % RING];
        /* Overwritten while copied? lwIP's thread wrote RING entries since `head`. */
        if (g_head.load(std::memory_order_acquire) - g_tail > RING) { g_tail++; continue; }
        g_tail++;
        take(s);
    }
    if (g_hasSession && esp_timer_get_time() - g_lastLocal > SILENT_US) {
        bool said = false;
        portENTER_CRITICAL(&g_mux);
        if (g_state == State::Locked) { g_state = State::Holdover; said = true; }
        else if (g_state == State::Locking) g_state = State::None;
        portEXIT_CRITICAL(&g_mux);
        if (said) Serial.println("[sync] plus de balise depuis 2 s : la carte continue seule, sur sa derive");
    }
}

State state() {
    portENTER_CRITICAL(&g_mux); const State s = g_state; portEXIT_CRITICAL(&g_mux);
    return s;
}

int64_t toMasterUs(int64_t local) {
    portENTER_CRITICAL(&g_mux); const Mapping m = g_map; portEXIT_CRITICAL(&g_mux);
    return m.valid ? local - offsetAt(m, local) : local;
}

int64_t toLocalUs(int64_t master) {
    portENTER_CRITICAL(&g_mux); const Mapping m = g_map; portEXIT_CRITICAL(&g_mux);
    if (!m.valid) return master;
    const int64_t guess = master + offsetAt(m, master + m.a);   // the drift is tiny: one step is enough
    return master + offsetAt(m, guess);
}

int64_t masterNowUs() { return toMasterUs(esp_timer_get_time()); }

bool timeline(Timeline& out) {
    portENTER_CRITICAL(&g_mux);
    const bool ok = g_map.valid;
    out = g_timeline;
    portEXIT_CRITICAL(&g_mux);
    return ok;
}

String statusJson() {
    portENTER_CRITICAL(&g_mux);
    const Mapping m = g_map; const Timeline tl = g_timeline; const State st = g_state;
    portEXIT_CRITICAL(&g_mux);
    const int64_t now = esp_timer_get_time();
    char b[512];
    int n = snprintf(b, sizeof b,
        "{\"state\":\"%s\",\"port\":%u,\"session\":\"%08x\",\"received\":%u,\"lost\":%u,\"last_ms\":%lld,"
        "\"seconds\":%d,\"offset_us\":%lld,\"drift_ppm\":%.2f,\"residual_us\":%.0f,\"spread_us\":%lld,\"lead_us\":%u,"
        "\"master_us\":%lld",
        stateName(st), (unsigned)PORT, (unsigned)g_session, (unsigned)g_received, (unsigned)g_lost,
        g_hasSession ? (long long)((now - g_lastLocal) / 1000) : -1LL,
        g_nBuckets, m.valid ? (long long)offsetAt(m, now) : 0LL, m.ppm, g_residualUs, (long long)g_spreadUs,
        (unsigned)m.leadUs, (long long)(m.valid ? now - offsetAt(m, now) : 0));
    if (m.valid && tl.on && tl.beatUs > 0.0f)
        n += snprintf(b + n, sizeof b - n, ",\"timeline\":{\"num\":%u,\"den\":%u,\"bpm\":%.3f,\"bar0_us\":%lld}",
                      tl.num, tl.den, 60000000.0 / tl.beatUs * 4.0 / (tl.den ? tl.den : 4), (long long)tl.bar0Us);
    // The radio's modem sleep: asleep, the beacon waits for the access point's DTIM (PROPOSITION_PROTOCOLE_HORLOGE).
    wifi_ps_type_t ps;
    const char* sleep = esp_wifi_get_ps(&ps) != ESP_OK ? "off"
                      : ps == WIFI_PS_NONE ? "none" : ps == WIFI_PS_MIN_MODEM ? "min_modem" : "max_modem";
    snprintf(b + n, sizeof b - n, ",\"wifi_sleep\":\"%s\"}", sleep);
    return String(b);
}

}  // namespace SharedClock
