#pragma once
#include <stdint.h>

/* THE GRID THAT RULES (nidmi CUECAST_SPEC.md §6) — where the beats fall, in this card's local time
 * (esp_timer µs). The master's grid when the master rules (SharedClock::masterRules: followed, and
 * it beats or plays a cue); otherwise the card's own measured cue while it plays; otherwise none —
 * grid() is silent, like a cue « without click ». A grid beaten by a conductor is not a formula: it
 * is not a Grid here, but the conductor's beats (Beat::nextTap, tactus()).
 *
 * Read from anywhere: the scripts read it under their own lock (MappingEngine::Verrou), the
 * sequencer under its own; SharedClock takes its mutex for microseconds. */
namespace Beat {

struct Grid {
    int64_t bar0Us = 0;     // the first barline (bar 1, beat 0), local time
    double  beatUs = 0.0;   // one beat
    uint8_t num = 4, den = 4;
    bool    dotted = false; // the beat is the dotted note value: a quarter is beatUs / 1.5 × den / 4
    bool    master = false; // the master's, not the card's own
    int64_t changeUs = 0;   // local time the next grid (or no grid) begins, announced; 0: none.
                            // Set also when grid() returns false: when a grid will begin.
};

bool grid(int64_t nowLocalUs, Grid& out);
/* The same, the MASTER's grid heard `leadUs` early (what plays on it sounds on the beat); the card's own as it is. */
bool gridAhead(int64_t nowLocalUs, int64_t leadUs, Grid& out);

/* The conductor's next beat strictly after afterLocalUs (CUECAST_SPEC §7): its local time, its bar
 * and its beat (from 0); num 0 = a free tactus, `bar` is then the beat's number. False when the
 * master does not rule, or its grid is not beaten, or no beat came yet. */
struct Tap { int64_t atUs = 0; int32_t bar = 0; uint8_t beat = 0, num = 0, den = 0; };
bool nextTap(int64_t afterLocalUs, int64_t nowLocalUs, Tap& out);

/* One MIDI clock tick (24 per quarter note) of this grid, µs. */
inline double midiTickUs(const Grid& g) { return g.beatUs * (g.den ? g.den : 4) / (g.dotted ? 144.0 : 96.0); }

}  // namespace Beat
