#include "GroupGo.h"
#include "GroupGoCore.h"
#include <atomic>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "SharedClock.h"
#include "../audio/AudioEngine.h"
#include "../audio/I2sOut.h"
#include "../config/Live.h"
#include "../mapping/CueStore.h"

namespace GroupGo {
namespace {

constexpr uint32_t RING = 32;
constexpr int ACKS = 32;

struct Heard { Order o; int64_t arrivalUs; uint32_t ip; uint16_t port; };
enum : uint8_t { FREE, WAITING, READY };
struct Answer { std::atomic<uint8_t> state; int64_t dueUs; uint32_t ip; uint16_t port; uint8_t b[ACK]; };

Heard*  g_ring = nullptr;                 // PSRAM: lwIP's thread writes, the loop reads
Answer* g_acks = nullptr;                 // PSRAM: the loop writes, lwIP's thread sends
std::atomic<uint32_t> g_head{0};
uint32_t g_tail = 0;
std::atomic<bool> g_ready{false};
udp_pcb* g_pcb = nullptr;                 // the beacon's
uint8_t  g_chip[6];
Seen     g_seen;
int64_t  g_clickAt = 0;                   // local µs, 0: none
uint32_t g_orders = 0, g_copies = 0, g_missed = 0;
int32_t  g_lastMarginUs = 0;

bool prepare() {
    if (g_ready.load(std::memory_order_acquire)) return true;
    const uint64_t mac = ESP.getEfuseMac();
    for (int i = 0; i < 6; i++) g_chip[i] = (uint8_t)(mac >> (8 * i));
    if (!g_ring) g_ring = (Heard*)heap_caps_calloc(RING, sizeof(Heard), MALLOC_CAP_SPIRAM);
    if (!g_acks) g_acks = (Answer*)heap_caps_calloc(ACKS, sizeof(Answer), MALLOC_CAP_SPIRAM);
    if (!g_ring || !g_acks) return false;
    g_ready.store(true, std::memory_order_release);
    return true;
}

/* lwIP's thread. */
void sendReady(void*) {
    for (int i = 0; i < ACKS; i++) {
        Answer& a = g_acks[i];
        if (a.state.load(std::memory_order_acquire) != READY) continue;
        if (pbuf* p = g_pcb ? pbuf_alloc(PBUF_TRANSPORT, ACK, PBUF_RAM) : nullptr) {
            pbuf_take(p, a.b, ACK);
            ip_addr_t to; ip_addr_set_ip4_u32(&to, a.ip);
            udp_sendto(g_pcb, p, &to, a.port);
            pbuf_free(p);
        }
        a.state.store(FREE, std::memory_order_release);   // a lost answer: the sender asks again
    }
}

uint8_t perform(const Order& o, int64_t due) {
    switch (o.gesture) {
        case PROBE: return DONE;
        case CUE:   return Cues::gotoAt(o.cue, true, due) ? DONE : REFUSED;
        case GO:    return Cues::gotoAt(-1, false, due) ? DONE : REFUSED;
        case STOP:  Cues::arreter(); return DONE;
        case PLAY:  Cues::demarrer(); return DONE;
        case PAUSE: Cues::pauser(); return DONE;
        case PREV:  Cues::precedent(); return DONE;
        /* The room's test, heard: never over a cue, never on a locked card. */
        case CLICK: if (Live::verrouille() || Cues::enLecture()) return REFUSED;
                    g_clickAt = due ? due : 1; return DONE;
        default:    return REFUSED;
    }
}

/* The gestures that carry no date of their own in the sequencer (stop, play, pause, back) wait here. */
struct Later { bool on; Order o; int64_t due; } g_later = {};

void acknowledge(const Heard& h, uint8_t result, int copies, const SharedClock::Quality& q, bool same) {
    int free = -1;
    for (int i = 0; i < ACKS; i++) if (g_acks[i].state.load(std::memory_order_acquire) == FREE) { free = i; break; }
    if (free < 0) { g_missed++; return; }
    Answer& a = g_acks[free];
    uint8_t* b = a.b;
    memset(b, 0, ACK); memcpy(b, "NGOA", 4);
    const int64_t arrived = SharedClock::toMasterUs(h.arrivalUs);
    b[4] = 1; b[5] = (uint8_t)SharedClock::state(); b[6] = (uint8_t)copies; b[7] = h.o.gesture;
    write<uint32_t>(b + 8, h.o.id); memcpy(b + 12, g_chip, 6);
    b[18] = result; b[19] = 0;
    write<uint32_t>(b + 20, q.session);
    write<int32_t>(b + 24, same ? (int32_t)(arrived - h.o.sentUs) : 0);
    write<int32_t>(b + 28, same && h.o.atUs ? (int32_t)(h.o.atUs - arrived) : 0);
    write<int64_t>(b + 32, arrived);
    write<uint16_t>(b + 40, (uint16_t)I2sOut::latencyMs());
    b[42] = (uint8_t)(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0);
    write<uint32_t>(b + 44, q.spreadUs); write<uint32_t>(b + 48, q.residualUs);
    write<uint32_t>(b + 52, q.lost); write<uint32_t>(b + 56, q.received);
    a.dueUs = h.arrivalUs + staggerUs(g_chip, h.o.spreadMs); a.ip = h.ip; a.port = h.port;
    a.state.store(WAITING, std::memory_order_release);
}

}  // namespace

bool receive(udp_pcb* pcb, pbuf* p, uint32_t ip, uint16_t port, int64_t arrivalUs) {
    uint8_t head[HEAD];
    if (p->tot_len < HEAD || pbuf_copy_partial(p, head, HEAD, 0) != HEAD || memcmp(head, "NGOD", 4)) return false;
    if (!g_ready.load(std::memory_order_acquire)) return true;
    Heard h; int count = 0;
    if (!parseHead(head, p->tot_len, h.o, count) || (h.o.flags & RELAYS_ONLY)) return true;
    bool mine = false;
    for (int i = 0; i < count && !mine; i++) {
        uint8_t e[ENTRY];
        if (pbuf_copy_partial(p, e, ENTRY, HEAD + i * ENTRY) != ENTRY) break;
        mine = parseEntry(e, g_chip, h.o);
    }
    if (!mine && !(h.o.flags & EVERYONE)) return true;
    if (!mine) h.o.gesture = PROBE;
    h.arrivalUs = arrivalUs; h.ip = ip; h.port = port;
    g_pcb = pcb;
    const uint32_t n = g_head.load(std::memory_order_relaxed);
    g_ring[n % RING] = h;
    g_head.store(n + 1, std::memory_order_release);
    return true;
}

void service() {
    if (!prepare()) return;
    const int64_t now = esp_timer_get_time();
    if (g_clickAt && now >= g_clickAt - AudioEngine::clockLeadUs()) { g_clickAt = 0; AudioEngine::click(true); }
    if (g_later.on && now >= g_later.due) { g_later.on = false; perform(g_later.o, g_later.due); }

    const uint32_t head = g_head.load(std::memory_order_acquire);
    if (head - g_tail > RING) { g_missed += head - g_tail - RING; g_tail = head - RING; }   // copies follow
    while (g_tail != head) {
        const Heard h = g_ring[g_tail++ % RING];
        const SharedClock::Quality q = SharedClock::quality();
        const SharedClock::State st = SharedClock::state();
        const bool same = (st == SharedClock::State::Locked || st == SharedClock::State::Holdover) && q.session == h.o.session;
        const int copies = g_seen.note(h.o.id);
        uint8_t result = AGAIN | DONE;
        g_copies++;
        if (copies == 1) {
            const int64_t due = dueLocal(h.o.atUs, h.o.sentUs, h.arrivalUs, same, same ? SharedClock::toLocalUs(h.o.atUs) : 0);
            g_orders++;
            if (h.o.gesture != PROBE && h.o.atUs) g_lastMarginUs = (int32_t)(due - h.arrivalUs);
            const bool own = h.o.gesture == PROBE || h.o.gesture == CUE || h.o.gesture == GO || h.o.gesture == CLICK;
            if (own || due <= esp_timer_get_time()) {
                if (h.o.gesture != PROBE && h.o.gesture != CLICK) g_later.on = false;   // the last order rules
                result = perform(h.o, due);
            } else { g_later = { true, h.o, due }; result = DONE; }
        }
        if (!same) result |= OTHER_CLOCK;
        if (h.o.flags & ACK_WANTED) acknowledge(h, result, copies, q, same);
    }

    bool any = false;
    for (int i = 0; i < ACKS; i++) {
        uint8_t s = g_acks[i].state.load(std::memory_order_acquire);
        if (s == WAITING && now >= g_acks[i].dueUs) { g_acks[i].state.store(READY, std::memory_order_release); s = READY; }
        any |= s == READY;
    }
    if (any) tcpip_try_callback(sendReady, nullptr);   // refused: the next turn asks again
}

String statusJson() {
    return "{\"orders\":" + String(g_orders) + ",\"copies\":" + String(g_copies) + ",\"missed\":" + String(g_missed)
         + ",\"last_margin_us\":" + String(g_lastMarginUs) + "}";
}

}  // namespace GroupGo
