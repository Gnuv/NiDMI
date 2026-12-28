#include "CardBeacon.h"
#include "GroupGo.h"
#include "SharedClock.h"
#include <atomic>
#include <string.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "lwip/netif.h"
#include "../audio/AudioEngine.h"
#include "../mapping/CueStore.h"
#include "../mapping/CompoStore.h"
#include "../mapping/Repertoire.h"
#include "../config/Instrument.h"
#include "../network/FixedIp.h"
#include "../config/Live.h"
#include "../config/SdCard.h"
#include "../hardware/Board.h"
#include "../server/ServerCore.h"
#include "../ui/WebApp.h"
#if defined(__has_include)
#  if __has_include("../nidmi_fw_version.h")
#    include "../nidmi_fw_version.h"
#  endif
#endif
#ifndef NIDMI_FW_VERSION
#define NIDMI_FW_VERSION "dev"
#endif
#ifndef NIDMI_FW_VARIANT
#define NIDMI_FW_VARIANT "?"
#endif

/* See CardBeacon.h.
 *
 * THE CALL, server → card, UDP 8011, 16 bytes, little-endian:
 *   0  "NWHO"
 *   4  version (1)
 *   5  flags (0)
 *   6  u16 period, ms — clamped to 500 … 60 000
 *   8  u16 the port to answer to (the source address is the server's)
 *  10  u8  lease, s — clamped to 3 … 60 (0: 15)
 *  11  reserved
 * A call with period 0 FORGETS its caller at once (a server that stops, a park frozen).
 *
 * THE BEACON, card → server: "NCRD", version (1), then one JSON object (no terminator):
 *   v, chip, fw, variant, board, app, webapp, sd, name (the instrument), num (its device number, 0: none),
 *   num_ip (its fixed IP: dhcp, unchecked, checking, fixed, fallback), compo, compo_name,
 *   up (ms since boot), period (ms), heap {free, block, min}, psram, audio {started, underruns,
 *   underruns_writes}, clock {state 0-3, session, spread_us, lost} (§528), transport {playing, pause, cue, count, armed}, locked, pages, why
 *   ("call" the first answer, "period", "change").
 *
 * Three parts, each alone on its data:
 *   - lwIP's thread writes the callers (onRecv) and sends (sendAll);
 *   - the loop decides when, and writes the text;
 *   - the callers' table is shared under a short spinlock. */
namespace CardBeacon {
namespace {

constexpr uint8_t VERSION = 1;
constexpr int MAX_CALLERS = 4;
constexpr size_t TEXT_MAX = 1024;
constexpr uint32_t MIN_PERIOD_MS = 500, MAX_PERIOD_MS = 60000;
constexpr uint32_t CHANGE_GAP_MS = 250;   // a change is said at once, but not more than 4 times a second
constexpr uint32_t WATCH_MS = 100;        // how often the loop looks for a change

struct Caller {
    bool     used;
    ip_addr_t ip;
    uint16_t port;
    uint32_t periodMs;
    int64_t  expiresUs;
    int64_t  calledUs;
    bool     fresh;         // not answered yet
};

Caller   g_callers[MAX_CALLERS];
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
udp_pcb* g_pcb = nullptr;
bool     g_opening = false;

char*    g_text = nullptr;               // PSRAM: the beacon being sent
size_t   g_len = 0;
std::atomic<bool> g_busy{false};         // the text is lwIP's until sendAll is done

uint32_t g_calls = 0, g_sent = 0, g_skipped = 0, g_failed = 0;
uint32_t g_lastSendMs = 0, g_lastWatchMs = 0;
uint32_t g_signature = 0;

/* ── lwIP's thread ───────────────────────────────────────────────────────── */
void onRecv(void*, udp_pcb* pcb, pbuf* p, const ip_addr_t* from, u16_t fromPort) {
    const int64_t arrival = esp_timer_get_time();   // first: a grouped GO's arrival is a measure (GroupGo)
    if (from && IP_IS_V4(from) && GroupGo::receive(pcb, p, ip_2_ip4(from)->addr, fromPort, arrival)) { pbuf_free(p); return; }
    uint8_t b[16];
    if (from && p->tot_len >= sizeof b && pbuf_copy_partial(p, b, sizeof b, 0) == sizeof b &&
        memcmp(b, "NWHO", 4) == 0 && b[4] == VERSION) {
        uint16_t period, port;
        memcpy(&period, b + 6, 2);
        memcpy(&port, b + 8, 2);
        const uint8_t lease = b[10];
        const int64_t now = esp_timer_get_time();
        portENTER_CRITICAL(&g_mux);
        g_calls++;
        int slot = -1, oldest = 0;
        for (int i = 0; i < MAX_CALLERS; i++) {
            Caller& c = g_callers[i];
            if (c.used && c.port == port && ip_addr_cmp(&c.ip, from)) { slot = i; break; }
            if (slot == -1 && !c.used) slot = -2 - i;   // the first free one, kept aside
            if (c.used && g_callers[oldest].used && c.calledUs < g_callers[oldest].calledUs) oldest = i;
        }
        if (period == 0) {
            if (slot >= 0) g_callers[slot].used = false;   // « forget me »
        } else {
            const bool known = slot >= 0;
            const int i = known ? slot : (slot <= -2 ? -2 - slot : oldest);
            Caller& c = g_callers[i];
            if (!known) { c.fresh = true; ip_addr_copy(c.ip, *from); c.port = port; }
            c.used = true;
            c.periodMs = period < MIN_PERIOD_MS ? MIN_PERIOD_MS : (period > MAX_PERIOD_MS ? MAX_PERIOD_MS : period);
            c.calledUs = now;
            c.expiresUs = now + (int64_t)(lease == 0 ? 15 : (lease < 3 ? 3 : (lease > 60 ? 60 : lease))) * 1000000LL;
        }
        portEXIT_CRITICAL(&g_mux);
    }
    pbuf_free(p);
}

void openPcb(void*) {
    g_pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (!g_pcb) { Serial.println("[balise] pas de socket UDP : le parc ne suivra pas cette carte"); return; }
    ip_set_option(g_pcb, SOF_BROADCAST);   // the call comes broadcast
    if (udp_bind(g_pcb, IP_ANY_TYPE, PORT) != ERR_OK) {
        Serial.printf("[balise] port %u occupe : le parc ne suivra pas cette carte\n", (unsigned)PORT);
        udp_remove(g_pcb); g_pcb = nullptr; return;
    }
    udp_recv(g_pcb, onRecv, nullptr);
}

/* To every caller still within its lease. The text stays the loop's again after. */
void sendAll(void*) {
    Caller to[MAX_CALLERS];
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&g_mux);
    memcpy(to, g_callers, sizeof to);
    portEXIT_CRITICAL(&g_mux);
    for (int i = 0; i < MAX_CALLERS && g_pcb; i++) {
        if (!to[i].used || to[i].expiresUs < now) continue;
        pbuf* p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)g_len, PBUF_RAM);
        if (!p) { g_failed++; continue; }
        pbuf_take(p, g_text, (u16_t)g_len);
        if (udp_sendto(g_pcb, p, &to[i].ip, to[i].port) == ERR_OK) g_sent++; else g_failed++;
        pbuf_free(p);
    }
    g_busy.store(false, std::memory_order_release);
}

/* ── The loop ────────────────────────────────────────────────────────────── */
const char* chipId() {
    static char id[13] = "";
    if (!id[0]) {
        const uint64_t mac = ESP.getEfuseMac();
        snprintf(id, sizeof id, "%02x%02x%02x%02x%02x%02x",
                 (unsigned)(mac & 0xff), (unsigned)((mac >> 8) & 0xff), (unsigned)((mac >> 16) & 0xff),
                 (unsigned)((mac >> 24) & 0xff), (unsigned)((mac >> 32) & 0xff), (unsigned)((mac >> 40) & 0xff));
    }
    return id;
}

/* What the park shows that can change between two periods, folded: a change is said at once. */
uint32_t signature() {
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    mix((uint32_t)Cues::indexCourant());
    mix(Cues::enLecture() ? 1u : 0u);
    mix(Cues::enPause() ? 1u : 0u);
    mix((uint32_t)Cues::nombre());
    mix(Live::verrouille() ? 1u : 0u);
    mix(Repertoire::numeroOuvert());
    mix(Compo::revision());          // what the composition is (§479): the Conducteur shows what the card holds
    mix(nidmi_ws_pages());
    mix((uint32_t)SharedClock::state()); mix(SharedClock::quality().session);   // the clock it follows (§528)
    mix(Instrument::number());       // its device number (§482)
    return h;
}

void build(const char* why, uint32_t periodMs) {
    const AudioEngine::Metriques m = AudioEngine::metriques();
    const SharedClock::Quality q = SharedClock::quality();
    memcpy(g_text, "NCRD", 4);
    g_text[4] = (char)VERSION;
    char* o = g_text + 5;
    const size_t room = TEXT_MAX - 5;
    int n = snprintf(o, room,
        "{\"v\":1,\"chip\":\"%s\",\"fw\":\"%s\",\"variant\":\"%s\",\"board\":\"%s\",\"app\":\"%s\","
        "\"webapp\":\"%s\",\"sd\":\"%s\",\"name\":%s,\"num\":%u,\"num_ip\":\"%s\",\"compo\":%u,\"compo_name\":%s,\"rev\":\"%08x\",\"up\":%lu,\"period\":%lu,"
        "\"heap\":{\"free\":%u,\"block\":%u,\"min\":%u},\"psram\":%u,"
        "\"audio\":{\"started\":%s,\"underruns\":%lu,\"underruns_writes\":%lu},"
        "\"transport\":{\"playing\":%s,\"pause\":%s,\"cue\":%d,\"count\":%d,\"armed\":%d},"
        "\"clock\":{\"state\":%d,\"session\":\"%08x\",\"spread_us\":%u,\"lost\":%u},"
        "\"locked\":%s,\"pages\":%u,\"why\":\"%s\"}",
        chipId(), NIDMI_FW_VERSION, NIDMI_FW_VARIANT, Board::NAME, WebApp::appVersion(),
        WebApp::stateName(), SdCard::state(), Repertoire::jsonDe(Instrument::nom()).c_str(), (unsigned)Instrument::number(), FixedIp::state(),
        (unsigned)Repertoire::numeroOuvert(), Repertoire::jsonDe(Repertoire::nomOuvert()).c_str(), (unsigned)Compo::revision(),
        (unsigned long)millis(), (unsigned long)periodMs,
        (unsigned)m.heapLibre, (unsigned)m.heapPlusGrosBloc, (unsigned)m.heapMiniJamais, (unsigned)m.psramLibre,
        m.demarre ? "true" : "false", (unsigned long)m.sousAlimentations, (unsigned long)m.retardsEcritures,
        Cues::enLecture() ? "true" : "false", Cues::enPause() ? "true" : "false",
        Cues::indexCourant(), Cues::nombre(), Cues::armee(),
        (int)SharedClock::state(), (unsigned)q.session, (unsigned)q.spreadUs, (unsigned)q.lost,
        Live::verrouille() ? "true" : "false", (unsigned)nidmi_ws_pages(), why);
    if (n < 0 || (size_t)n >= room) n = 0;   // never a cut JSON: nothing rather than a lie
    g_len = n ? 5 + (size_t)n : 0;
}

}  // namespace

bool begin() {
    if (g_pcb || g_opening) return true;
    if (!netif_list) return false;   // no interface yet: lwIP's thread may not run (see SharedClock)
    if (!g_text) g_text = (char*)heap_caps_malloc(TEXT_MAX, MALLOC_CAP_SPIRAM);
    if (!g_text) { Serial.println("[balise] pas de PSRAM : le parc ne suivra pas cette carte"); return true; }
    g_opening = tcpip_callback(openPcb, nullptr) == ERR_OK;
    return g_opening;
}

void service() {
    if (!g_text || g_busy.load(std::memory_order_acquire)) return;
    const uint32_t nowMs = millis();
    const int64_t nowUs = esp_timer_get_time();

    /* Who listens, and is anyone due? The shortest period among the callers rules. */
    bool any = false, fresh = false;
    uint32_t period = MAX_PERIOD_MS;
    portENTER_CRITICAL(&g_mux);
    for (Caller& c : g_callers) {
        if (!c.used) continue;
        if (c.expiresUs < nowUs) { c.used = false; continue; }
        any = true;
        if (c.periodMs < period) period = c.periodMs;
        if (c.fresh) { fresh = true; c.fresh = false; }
    }
    portEXIT_CRITICAL(&g_mux);
    if (!any) return;

    const char* why = nullptr;
    if (fresh) why = "call";
    else if (nowMs - g_lastSendMs >= period) why = "period";
    else if (nowMs - g_lastWatchMs >= WATCH_MS) {
        g_lastWatchMs = nowMs;
        if (nowMs - g_lastSendMs >= CHANGE_GAP_MS && signature() != g_signature) why = "change";
    }
    if (!why) return;

    g_signature = signature();
    build(why, period);
    g_lastSendMs = nowMs;
    if (!g_len) { g_failed++; return; }
    g_busy.store(true, std::memory_order_release);
    if (tcpip_try_callback(sendAll, nullptr) != ERR_OK) { g_busy.store(false); g_skipped++; }
}

String statusJson() {
    const int64_t now = esp_timer_get_time();
    String j = "{\"port\":" + String(PORT) + ",\"calls\":" + String(g_calls) + ",\"sent\":" + String(g_sent) +
               ",\"skipped\":" + String(g_skipped) + ",\"failed\":" + String(g_failed) + ",\"callers\":[";
    Caller to[MAX_CALLERS];
    portENTER_CRITICAL(&g_mux);
    memcpy(to, g_callers, sizeof to);
    portEXIT_CRITICAL(&g_mux);
    bool first = true;
    for (const Caller& c : to) {
        if (!c.used || c.expiresUs < now) continue;
        char ip[48];
        ipaddr_ntoa_r(&c.ip, ip, sizeof ip);
        j += first ? "{" : ",{";
        first = false;
        j += "\"addr\":\"" + String(ip) + "\",\"port\":" + String(c.port) + ",\"period_ms\":" + String(c.periodMs) +
             ",\"lease_left_ms\":" + String((long)((c.expiresUs - now) / 1000)) + "}";
    }
    return j + "]}";
}

}  // namespace CardBeacon
