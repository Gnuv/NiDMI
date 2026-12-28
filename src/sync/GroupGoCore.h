#pragma once
/* THE GROUPED GO, the packets (MESURES §528). No Arduino here: tested on the computer
 * (hardware/bench/sync/group_go_test.sh of the app's repository). Little-endian.
 *
 * THE ORDER, server → cards, UDP 8011 (the beacon's port), broadcast or unicast:
 *   0 "NGOD"   4 version (1)   5 flags   6 count   7 the acknowledgements' spread, ms
 *   8 u32 id   12 i64 at, µs of the master's time (0: on arrival)   20 i64 sent, the same clock
 *  28 u32 the clock's session (Cuecast)
 *  32 count × 10: chip[6], u8 gesture, u8 0, u16 cue (from 0)
 * One packet carries a gesture for each of 140 cards, each its own. Sent several times: the later
 * copies name only the cards that have not answered; an id already done is acknowledged, not redone.
 *
 * THE ACKNOWLEDGEMENT, card → sender, 60 bytes:
 *   0 "NGOA"   4 version (1)   5 clock state (0 none, 1 locking, 2 locked, 3 holdover)
 *   6 copies heard   7 gesture   8 u32 id   12 chip[6]   18 result   19 kind (0 a card, 1 a relay)
 *  20 u32 session followed   24 i32 journey, µs (arrival - sent; only when the clock is the sender's)
 *  28 i32 margin, µs (at - arrival)   32 i64 the master's time as this card has it, at arrival
 *  40 u16 output latency, ms   42 i8 RSSI (0: no WiFi)   43 0   44 u32 spread, µs   48 u32 residual, µs
 *  52 u32 beacons lost   56 u32 beacons received */
#include <stdint.h>
#include <string.h>

namespace GroupGo {

constexpr int HEAD = 32, ENTRY = 10, ACK = 60, MAX_ENTRIES = 140;
enum Flag : uint8_t { ACK_WANTED = 1, RELAYS_ONLY = 2, EVERYONE = 4 };   // EVERYONE: a probe, no entry needed
enum Gesture : uint8_t { PROBE = 0, CUE = 1, GO = 2, STOP = 3, PLAY = 4, PAUSE = 5, PREV = 6, CLICK = 7 };
enum Result : uint8_t { DONE = 1, REFUSED = 2, OTHER_CLOCK = 4, AGAIN = 8 };

struct Order {
    uint8_t  flags = 0, gesture = PROBE, spreadMs = 0;
    uint16_t cue = 0;
    uint32_t id = 0, session = 0;
    int64_t  atUs = 0, sentUs = 0;
};

template <class T> inline T read(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
template <class T> inline void write(uint8_t* p, T v) { memcpy(p, &v, sizeof v); }

/* The head; false when it is not one of ours. `count` entries follow. */
inline bool parseHead(const uint8_t* b, int n, Order& o, int& count) {
    if (n < HEAD || memcmp(b, "NGOD", 4) || b[4] != 1) return false;
    o.flags = b[5]; count = b[6]; o.spreadMs = b[7];
    o.id = read<uint32_t>(b + 8); o.atUs = read<int64_t>(b + 12); o.sentUs = read<int64_t>(b + 20);
    o.session = read<uint32_t>(b + 28);
    return count <= MAX_ENTRIES && n >= HEAD + count * ENTRY;
}
/* This entry, if it is `chip`'s. */
inline bool parseEntry(const uint8_t* e, const uint8_t chip[6], Order& o) {
    if (memcmp(e, chip, 6)) return false;
    o.gesture = e[6]; o.cue = read<uint16_t>(e + 8);
    return true;
}

/* WHEN it is due here, local µs. `sameClock`: this card follows the sender's clock, and `atLocal` is
 * the date in local time. Otherwise the date means nothing here: the order waits as long as the
 * sender gave it (at - sent) from its arrival — late by the journey only, never lost, never hours away. */
inline int64_t dueLocal(int64_t atUs, int64_t sentUs, int64_t arrivalUs, bool sameClock, int64_t atLocal) {
    if (!atUs) return arrivalUs;
    if (sameClock) return atLocal;
    const int64_t wait = atUs - sentUs;
    return arrivalUs + (wait < 0 ? 0 : wait > 10000000 ? 10000000 : wait);
}

/* The ids done lately: a copy is not a second GO. */
class Seen {
 public:
    /* How many times `id` was heard, this one included. */
    int note(uint32_t id) {
        for (int i = 0; i < KEPT; i++) if (_n[i] && _id[i] == id) return _n[i] < 255 ? ++_n[i] : 255;
        _id[_at] = id; _n[_at] = 1; _at = (_at + 1) % KEPT;
        return 1;
    }
 private:
    static constexpr int KEPT = 16;
    uint32_t _id[KEPT] = {}; uint8_t _n[KEPT] = {}; int _at = 0;
};

/* A stable place in the spread for each card: a hundred answers do not leave together. */
inline uint32_t staggerUs(const uint8_t chip[6], uint8_t spreadMs) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 6; i++) h = (h ^ chip[i]) * 16777619u;
    return spreadMs ? (h >> 8) % (spreadMs * 1000u) : 0;
}

}  // namespace GroupGo
