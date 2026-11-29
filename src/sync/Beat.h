#pragma once
#include <stdint.h>

/* THE GRID THAT RULES (nidmi PROPOSITION_HORLOGE.md §3) — where the beats fall, in this card's
 * local time (esp_timer µs). The master's measured cue when the card follows one (SharedClock:
 * locked or holdover, a measured cue announced); otherwise the card's own measured cue while it
 * plays; otherwise none — click() is silent, like a cue « without click ».
 *
 * Read from anywhere, no lock taken but short spinlocks: the scripts read it under their own
 * lock (MappingEngine::Verrou), the sequencer under its own. */
namespace Beat {

struct Grid {
    int64_t bar0Us = 0;     // the first barline, local time
    double  beatUs = 0.0;   // one beat of the signature
    uint8_t num = 4, den = 4;
    bool    master = false; // the master's, not the card's own
    int64_t changeUs = 0;   // local time the next grid begins (the master announced it); 0: none
};

bool grid(int64_t nowLocalUs, Grid& out);

}  // namespace Beat
