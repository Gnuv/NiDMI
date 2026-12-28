#pragma once
#include <Arduino.h>
#include "cuecast.h"

/* THE SHARED CLOCK — NiDMI Cuecast, as this card follows it (nidmi CUECAST_SPEC.md).
 *
 * A master (the Salle's server, wired to the router) broadcasts an 80-byte BEACON ten times a second
 * on UDP 8010: its own monotonic time (layer 0), the grid (layer 1), the conductor's beats (layer 2)
 * and the form of its cue list (layer 3). Nobody answers it: the traffic is the same for 5 cards or
 * 200. The protocol's portable core (cuecast.c) estimates the master's time and reads the layers.
 *
 * Received in lwIP's thread (core 0, priority 18) by the raw API, stamped there, copied into a small
 * ring in PSRAM — no task, no stack, no queue that can overflow: losing a beacon costs nothing (it
 * is not MIDI). The loop drains the ring into the core. The core is not thread-safe: every call
 * goes through one mutex, held for microseconds (never any I/O under it).
 *
 * Without a master nothing changes: masterNowUs() is the local time. */
namespace SharedClock {

constexpr uint16_t PORT = CUECAST_PORT;

enum class State : uint8_t { None, Locking, Locked, Holdover };

/* Opens UDP 8010 (from the loop). False while the card has no network interface: ask again. */
bool begin();
/* In the loop, every turn: drains the ring into the core. */
void service();

State state();
/* The master's time now (µs), or the local time when there is none. */
int64_t masterNowUs();
int64_t toMasterUs(int64_t localUs);
int64_t toLocalUs(int64_t masterUs);

/* THE MASTER RULES the card's grid when it is followed (locked, holdover) and says something about
 * it: a grid runs, or a cue plays, is paused, or is scheduled — then its grid, or its absence (a cue
 * without grid), is the card's. A master that plays nothing and beats nothing rules nothing: the
 * card's own measured cue does (MESURES §375). */
bool masterRules(int64_t localUs);

/* The master's grid at localUs (layer 1, or layer 2 when `tactus`). Local times. */
struct Grid {
    int64_t beatStartUs = 0;   // the start of the beat localUs falls in (tactus: the last beaten beat)
    int32_t bar = 0;           // from 1 (≤ 0 in a count-in); a free tactus: the beat's number
    uint8_t beat = 0;          // within the bar, from 0
    uint8_t num = 0, den = 0;  // num 0: a free tactus
    bool    dotted = false;    // the beat is the dotted note value (6/8 beaten in two)
    double  beatUs = 0.0;      // one beat (tactus: the conductor's latest period, 0 before two beats)
    bool    tactus = false;
    int64_t changeUs = 0;      // the next grid (or the grid's end) is announced: when, local; 0 none
};
bool position(int64_t localUs, Grid& out);
/* No grid at localUs, but one is announced: when it begins (local µs), else 0. */
int64_t gridBeginsUs(int64_t localUs);

/* The conductor's next beat strictly after afterLocalUs (layer 2): false when the grid is not beaten,
 * or its next beat is not beaten yet, or it was heard too late to be a beat (CUECAST_SPEC §7.4). */
bool nextTap(int64_t afterLocalUs, int64_t nowLocalUs, Grid& out);

/* Which clock, and how well it is followed: said to the server (the beacon, the grouped GO's answers). */
struct Quality { uint32_t session = 0, spreadUs = 0, residualUs = 0, lost = 0, received = 0; };
Quality quality();
/* A DATED ORDER in local time (MESURES §528): `at` µs of the master `session` (0: not said), given `inUs`
 * ahead (-1: not said). This card follows that master: its date. Another, or none: the date means nothing
 * here (it could be hours away) — after `inUs`, or at once. */
int64_t dueLocalUs(int64_t at, uint32_t session, int64_t inUs);

/* GET /api/sync */
String statusJson();

}  // namespace SharedClock
