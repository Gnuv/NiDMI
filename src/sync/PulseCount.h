#pragma once
#include <math.h>
#include <stdint.h>

/* THE PULSES OF A GRID, SAID ONE BY ONE (nidmi MESURES §524): the MIDI clock's ticks, the click's beats. Each is dated
 * from the grid's first barline, never added up. The grid may change under the count — the next cue, another tempo, the
 * master heard or lost: what was already said near an instant is not said again there, and nothing is skipped.
 * No Arduino: tested on the computer (nidmi, hardware/bench/pulse_count_test.sh). One task owns a count. */
struct PulseCount {
    int64_t bar0 = 0, next = 0, lastAt = 0;   // next: the number of the pulse to say; lastAt: when the last one was due
    double  step = 0.0;
    bool    began = false;

    void stop() { began = false; step = 0.0; }

    void follow(int64_t bar0Us, double stepUs, int64_t nowUs) {
        if (step > 0.0 && bar0Us == bar0 && fabs(stepUs - step) < 1e-6) return;
        bar0 = bar0Us; step = stepUs;
        if (began) {
            /* Already said: what falls no later than a hair after the last one. */
            const double hair = step / 2 < 60000.0 ? step / 2 : 60000.0;
            next = (int64_t)floor(((double)(lastAt - bar0) + hair) / step) + 1;
            if (next < 0) next = 0;
        } else {
            /* The cue has just been applied: its first pulses are said, late, and the count is whole. */
            const int64_t el = nowUs - bar0;
            next = el < 250000 ? 0 : (int64_t)floor((double)el / step) + 1;
            lastAt = atUs(next - 1); began = true;
        }
    }
    int64_t atUs(int64_t n) const { return bar0 + (int64_t)((double)n * step); }
    /* How many are due, `most` at the most: further behind, the oldest are dropped. `last`: the number of the last one. */
    int take(int64_t nowUs, int most, int64_t& last) {
        if (step <= 0.0 || nowUs < atUs(next)) return 0;
        int64_t k = (int64_t)floor((double)(nowUs - bar0) / step);
        if (k < next) k = next;                // the rounding of atUs
        const int64_t n = k - next + 1;
        next = k + 1; last = k; lastAt = atUs(k);
        return n > most ? 1 : (int)n;
    }
};
