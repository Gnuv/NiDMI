#include "Beat.h"
#include "SharedClock.h"
#include "../mapping/CueStore.h"

namespace Beat {

bool grid(int64_t nowLocalUs, Grid& out) {
    out.changeUs = 0;
    if (SharedClock::masterRules(nowLocalUs)) {
        /* The master's grid, or its absence: a cue without grid silences grid(), and a beaten grid
         * is no formula. The next grid, announced ahead, rules from its instant: a beacon lost at
         * the change costs nothing (the core reads it at the time asked). */
        SharedClock::Grid g;
        if (!SharedClock::position(nowLocalUs, g) || g.tactus || g.beatUs <= 0.0 || !g.num) {
            if (!g.tactus) out.changeUs = SharedClock::gridBeginsUs(nowLocalUs);
            return false;
        }
        out.bar0Us = g.beatStartUs - (int64_t)((double)((int64_t)(g.bar - 1) * g.num + g.beat) * g.beatUs);
        out.beatUs = g.beatUs; out.num = g.num; out.den = g.den ? g.den : 4; out.dotted = g.dotted;
        out.master = true; out.changeUs = g.changeUs;
        return true;
    }
    if (!Cues::meterGrid(out.bar0Us, out.beatUs, out.num, out.den)) return false;
    out.dotted = false; out.master = false;
    return true;
}

bool nextTap(int64_t afterLocalUs, int64_t nowLocalUs, Tap& out) {
    SharedClock::Grid g;
    if (!SharedClock::nextTap(afterLocalUs, nowLocalUs, g)) return false;
    out.atUs = g.beatStartUs; out.bar = g.bar; out.beat = g.beat; out.num = g.num; out.den = g.den;
    return true;
}

bool gridAhead(int64_t nowLocalUs, int64_t leadUs, Grid& out) {
  if (!leadUs) return grid(nowLocalUs, out);
  const bool on = grid(nowLocalUs + leadUs, out);
  if (on && !out.master) return grid(nowLocalUs, out);
  out.bar0Us -= leadUs;
  if (out.changeUs) out.changeUs -= leadUs;
  return on;
}

}  // namespace Beat
