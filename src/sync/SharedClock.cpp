#include "SharedClock.h"
#include "GroupGo.h"
#include <atomic>
#include <math.h>
#include <string.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "lwip/netif.h"

/* See SharedClock.h. Two parts, each alone on its data:
 *   - lwIP's thread writes the ring (onRecv), and only that;
 *   - the core's follower is the loop's to feed and anyone's to ask, under one mutex. */
namespace SharedClock {
namespace {

constexpr uint32_t RING = 32;          // 3 s of beacons at 10 Hz

struct Sample {
    int64_t local;                     // when it arrived, local time
    uint8_t b[CUECAST_SIZE];
};

Sample* g_ring = nullptr;              // PSRAM
std::atomic<uint32_t> g_head{0};       // written by lwIP's thread
uint32_t g_tail = 0;                   // the loop's
udp_pcb* g_pcb = nullptr;
bool g_opening = false;                // asked of lwIP's thread

cuecast_follower* g_f = nullptr;       // PSRAM; nullptr until begin()
uint32_t g_rejected = 0;               // datagrams on 8010 that are not Cuecast v1

/* The core's mutex: created at static initialisation, like the scripts' lock — creating a mutex
 * does not need the scheduler. Static: not a byte taken from the heap. Priority inheritance: a
 * script task waiting on the loop lifts it for the few microseconds it holds it. */
StaticSemaphore_t g_lockBuf;
SemaphoreHandle_t g_lock = xSemaphoreCreateMutexStatic(&g_lockBuf);
struct Lock {
    Lock()  { xSemaphoreTake(g_lock, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(g_lock); }
};

/* ── lwIP's thread ───────────────────────────────────────────────────────── */
void onRecv(void*, udp_pcb*, pbuf* p, const ip_addr_t*, u16_t) {
    const int64_t t = esp_timer_get_time();   // first: the arrival is the measure
    if (g_ring && p->tot_len >= CUECAST_SIZE) {
        const uint32_t h = g_head.load(std::memory_order_relaxed);
        Sample& s = g_ring[h % RING];
        if (pbuf_copy_partial(p, s.b, CUECAST_SIZE, 0) == CUECAST_SIZE && memcmp(s.b, "CUEC", 4) == 0) {
            s.local = t;
            g_head.store(h + 1, std::memory_order_release);
        }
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

const char* stateName(State s) {
    switch (s) { case State::Locking: return "locking"; case State::Locked: return "locked";
                 case State::Holdover: return "holdover"; default: return "none"; }
}

State fromCore(cuecast_state s) {
    switch (s) { case CUECAST_LOCKING: return State::Locking; case CUECAST_LOCKED: return State::Locked;
                 case CUECAST_HOLDOVER: return State::Holdover; default: return State::None; }
}

bool followed(cuecast_state s) { return s == CUECAST_LOCKED || s == CUECAST_HOLDOVER; }

void fromBeat(const cuecast_beat& b, Grid& out) {
    out.beatStartUs = cuecast_local_time(g_f, b.master_us);
    out.bar = b.bar; out.beat = b.beat;
    out.num = b.num; out.den = b.den & 0x7f; out.dotted = (b.den & CUECAST_DOTTED) != 0;
    out.beatUs = b.beat_us; out.tactus = b.tactus != 0;
}

/* Under the lock: the master time when the next grid (or the grid's end) is due, after `master`. */
int64_t nextChangeMaster(int64_t master) {
    const cuecast_beacon& b = g_f->grid;
    if (!(b.flags & CUECAST_NEXT_GRID) || b.next_us <= master) return 0;
    return b.next_us;
}

/* Under the lock. */
bool rules(int64_t local) {
    if (!g_f || !followed(cuecast_state_at(g_f, local)) || !g_f->has_beacon) return false;
    if (g_f->grid.flags & (CUECAST_GRID | CUECAST_NEXT_GRID)) return true;
    cuecast_form fm;
    if (!cuecast_form_at(g_f, cuecast_master_time(g_f, local), &fm)) return false;
    return fm.state == CUECAST_FORM_PLAYING || fm.state == CUECAST_FORM_PAUSED || fm.scheduled;
}

uint32_t g_lastSession = 0;
bool g_saidLocked = false;
State g_saidState = State::None;

}  // namespace

bool begin() {
    if (g_pcb || g_opening) return true;
    /* No interface yet (an autonomous instrument, no cable): lwIP's thread may not even run, and
     * tcpip_callback() would assert on its mailbox. Asked again later. */
    if (!netif_list) return false;
    if (!g_ring) g_ring = (Sample*)heap_caps_calloc(RING, sizeof(Sample), MALLOC_CAP_SPIRAM);
    if (!g_f) {
        cuecast_follower* f = (cuecast_follower*)heap_caps_calloc(1, sizeof(cuecast_follower), MALLOC_CAP_SPIRAM);
        if (f) { cuecast_init(f, nullptr); Lock l; g_f = f; }
    }
    if (!g_ring || !g_f) { Serial.println("[sync] pas de PSRAM : la carte ne suivra pas de maitre"); return true; }
    g_opening = tcpip_callback(openPcb, nullptr) == ERR_OK;
    return g_opening;
}

void service() {
    if (!g_ring || !g_f) return;
    const uint32_t head = g_head.load(std::memory_order_acquire);
    if (head - g_tail > RING) g_tail = head - RING;   // the loop fell 3 s behind: the oldest are gone
    while (g_tail != head) {
        Sample s = g_ring[g_tail % RING];
        /* Overwritten while copied? lwIP's thread wrote RING entries since `head`. */
        if (g_head.load(std::memory_order_acquire) - g_tail > RING) { g_tail++; continue; }
        g_tail++;
        Lock l;
        if (cuecast_receive(g_f, s.b, sizeof s.b, s.local) < 0) g_rejected++;
    }
    /* What changed, said on the console — outside the lock. */
    State st; uint32_t session; cuecast_stats stats;
    {
        Lock l;
        st = fromCore(cuecast_state_at(g_f, esp_timer_get_time()));
        cuecast_stats_get(g_f, &stats);
        session = stats.session;
    }
    if (session != g_lastSession && g_lastSession && st != State::None)
        Serial.printf("[sync] un autre maitre (session %08x) : la carte le suit\n", (unsigned)session);
    g_lastSession = session;
    if (st == State::Locked && !g_saidLocked) {
        g_saidLocked = true;
        Serial.printf("[sync] calee sur le maitre (session %08x) : derive %.1f ppm, residu %.0f us\n",
                      (unsigned)session, stats.drift_ppm, stats.residual_us);
    }
    if (st == State::Holdover && g_saidState == State::Locked)
        Serial.println("[sync] plus de balise depuis 2 s : la carte continue seule, sur sa derive");
    if (st != State::Locked && st != State::Holdover) g_saidLocked = false;
    g_saidState = st;
}

State state() {
    if (!g_f) return State::None;
    Lock l;
    return fromCore(cuecast_state_at(g_f, esp_timer_get_time()));
}

int64_t toMasterUs(int64_t local) {
    if (!g_f) return local;
    Lock l;
    return cuecast_master_time(g_f, local);
}

int64_t toLocalUs(int64_t master) {
    if (!g_f) return master;
    Lock l;
    return cuecast_local_time(g_f, master);
}

Quality quality() {
    Quality q;
    if (!g_f) return q;
    cuecast_stats s;
    { Lock l; cuecast_stats_get(g_f, &s); }
    q.session = s.session; q.spreadUs = (uint32_t)s.spread_us; q.residualUs = (uint32_t)s.residual_us;
    q.lost = s.lost; q.received = s.received;
    return q;
}

int64_t dueLocalUs(int64_t at, uint32_t session, int64_t inUs) {
    const State st = state();
    if ((st == State::Locked || st == State::Holdover) && (!session || quality().session == session)) return toLocalUs(at);
    return esp_timer_get_time() + (inUs < 0 ? 0 : inUs > 10000000 ? 10000000 : inUs);
}

int64_t masterNowUs() { return toMasterUs(esp_timer_get_time()); }

bool masterRules(int64_t local) {
    if (!g_f) return false;
    Lock l;
    return rules(local);
}

bool position(int64_t local, Grid& out) {
    if (!g_f) return false;
    Lock l;
    if (!rules(local)) return false;
    const int64_t m = cuecast_master_time(g_f, local);
    cuecast_beat b;
    if (!cuecast_position(g_f, m, &b, nullptr)) return false;
    fromBeat(b, out);
    const int64_t c = nextChangeMaster(m);
    out.changeUs = c ? cuecast_local_time(g_f, c) : 0;
    return true;
}

int64_t gridBeginsUs(int64_t local) {
    if (!g_f) return 0;
    Lock l;
    if (!rules(local)) return 0;
    const int64_t m = cuecast_master_time(g_f, local);
    cuecast_beat b;
    if (cuecast_position(g_f, m, &b, nullptr)) return 0;   // a grid runs
    const int64_t c = nextChangeMaster(m);
    return c ? cuecast_local_time(g_f, c) : 0;
}

bool nextTap(int64_t afterLocal, int64_t nowLocal, Grid& out) {
    if (!g_f) return false;
    Lock l;
    if (!rules(nowLocal)) return false;
    cuecast_beat b;
    if (!cuecast_next_beat(g_f, cuecast_master_time(g_f, afterLocal), cuecast_master_time(g_f, nowLocal), &b)) return false;
    if (!b.tactus) return false;
    fromBeat(b, out);
    out.changeUs = 0;
    return true;
}

String statusJson() {
    if (!g_f) return String("{\"state\":\"none\",\"protocol\":\"cuecast\",\"port\":") + PORT + "}";
    const int64_t now = esp_timer_get_time();
    cuecast_stats s; cuecast_state cs; int64_t master; int64_t last; uint32_t lead;
    cuecast_beat b; bool hasGrid; cuecast_form fm; bool hasForm; bool rule;
    {
        Lock l;
        cs = cuecast_state_at(g_f, now);
        cuecast_stats_get(g_f, &s);
        master = cuecast_master_time(g_f, now);
        last = g_f->last_local; lead = g_f->lead_us;
        hasGrid = cuecast_position(g_f, master, &b, nullptr);
        hasForm = cuecast_form_at(g_f, master, &fm);
        rule = rules(now);
    }
    char buf[860];
    int n = snprintf(buf, sizeof buf,
        "{\"protocol\":\"cuecast\",\"state\":\"%s\",\"port\":%u,\"session\":\"%08x\",\"generation\":%u,"
        "\"priority\":%u,\"received\":%u,\"lost\":%u,\"rejected\":%u,\"last_ms\":%lld,\"seconds\":%d,"
        "\"offset_us\":%lld,\"drift_ppm\":%.2f,\"residual_us\":%.0f,\"spread_us\":%lld,\"lead_us\":%u,"
        "\"master_us\":%lld,\"rules\":%s",
        stateName(fromCore(cs)), (unsigned)PORT, (unsigned)s.session, (unsigned)s.generation, (unsigned)s.priority,
        (unsigned)s.received, (unsigned)s.lost, (unsigned)g_rejected,
        cs != CUECAST_NONE ? (long long)((now - last) / 1000) : -1LL, s.seconds,
        (long long)(now - master), s.drift_ppm, s.residual_us, (long long)s.spread_us, (unsigned)lead,
        (long long)master, rule ? "true" : "false");
    if (hasGrid) {
        const unsigned den = b.den & 0x7f;
        const bool dotted = (b.den & CUECAST_DOTTED) != 0;
        /* The tempo in quarter notes per minute, as the cards say it elsewhere (sys.bpm). */
        const double q = b.beat_us > 0 ? 60000000.0 / b.beat_us * 4.0 / (den ? den : 4) * (dotted ? 1.5 : 1.0) : 0.0;
        n += snprintf(buf + n, sizeof buf - n,
                      ",\"grid\":{\"tactus\":%s,\"num\":%u,\"den\":%u,\"dotted\":%s,\"bpm\":%.3f,\"bar\":%d,\"beat\":%u}",
                      b.tactus ? "true" : "false", b.num, den, dotted ? "true" : "false", q, (int)b.bar, b.beat + 1);
    }
    if (hasForm) {
        static const char* names[] = { "idle", "playing", "paused", "stopped" };
        n += snprintf(buf + n, sizeof buf - n, ",\"form\":{\"state\":\"%s\",\"cue\":%.3f,\"next_cue\":%.3f,\"scheduled\":%s}",
                      names[fm.state & 3], fm.cue / 1000.0, fm.next_cue / 1000.0, fm.scheduled ? "true" : "false");
    }
    // The radio's modem sleep: asleep, the beacon waits for the access point's DTIM (PROPOSITION_PROTOCOLE_HORLOGE).
    wifi_ps_type_t ps;
    const char* sleep = esp_wifi_get_ps(&ps) != ESP_OK ? "off"
                      : ps == WIFI_PS_NONE ? "none" : ps == WIFI_PS_MIN_MODEM ? "min_modem" : "max_modem";
    snprintf(buf + n, sizeof buf - n, ",\"wifi_sleep\":\"%s\",\"group\":%s}", sleep, GroupGo::statusJson().c_str());
    return String(buf);
}

}  // namespace SharedClock
