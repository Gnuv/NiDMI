#pragma once
#include <Arduino.h>

/* THE SHARED CLOCK (nidmi PROPOSITION_HORLOGE.md) — the master's time, as this card estimates it.
 *
 * A master (the Salle's server, wired to the router) broadcasts a BEACON ten times a second on
 * UDP 8010: its own monotonic time, and the timeline that rules (its measured cue: tempo,
 * signature, first barline; the next one, announced ahead). Nobody answers it: the traffic is the
 * same for 5 cards or 200.
 *
 * Received in lwIP's thread (core 0, priority 18) by the raw API, stamped there, put in a small
 * ring in PSRAM — no task, no stack, no queue that can overflow: losing a beacon costs nothing
 * (it is not MIDI). The loop drains the ring and, once a second, fits a line to the MINIMUM
 * offset of each second (a delay only ever adds): the offset and the crystal's drift. A card
 * that stops hearing the master goes on along its line (holdover).
 *
 * Without a master nothing changes: masterNowUs() is the local time.
 * Beacon layout: PROPOSITION_HORLOGE.md §5. */
namespace SharedClock {

constexpr uint16_t PORT = 8010;

enum class State : uint8_t { None, Locking, Locked, Holdover };

/* The timeline the master announces (its measured cue), in the MASTER's time. */
struct Timeline {
    bool    on = false;        // a measured cue plays
    bool    plays = false;     // the master plays a cue, measured or not (flag 4): it rules the grid
    int64_t bar0Us = 0;        // its first barline
    float   beatUs = 0.0f;     // one beat of the signature
    uint8_t num = 4, den = 4;
    bool    hasNext = false;   // the next one is announced
    int64_t nextUs = 0;        // when it begins
    float   nextBeatUs = 0.0f;
    uint8_t nextNum = 4, nextDen = 4;
};

/* Opens UDP 8010 (from the loop). False while the card has no network interface: ask again. */
bool begin();
/* In the loop, every turn: drains the ring; fits once a second. */
void service();

State state();
/* The master's time now (µs), or the local time when there is none. */
int64_t masterNowUs();
int64_t toMasterUs(int64_t localUs);
int64_t toLocalUs(int64_t masterUs);
/* The master's timeline; false without a master (or before its first beacon). */
bool timeline(Timeline& out);

/* GET /api/sync */
String statusJson();

}  // namespace SharedClock
