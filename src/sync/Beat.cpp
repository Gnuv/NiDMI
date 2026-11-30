#include "Beat.h"
#include "SharedClock.h"
#include "../mapping/CueStore.h"

namespace Beat {

bool grid(int64_t nowLocalUs, Grid& out) {
    const SharedClock::State st = SharedClock::state();
    SharedClock::Timeline tl;
    /* The master rules when it PLAYS (flag 4) or announces a cue: a cue without click then silences
     * click(). A master that plays nothing — the Conductor stopped, the server merely running —
     * rules nothing: the card's own measured cue does (MESURES §375). */
    if ((st == SharedClock::State::Locked || st == SharedClock::State::Holdover) && SharedClock::timeline(tl)
        && (tl.plays || tl.on || tl.hasNext)) {
        /* The next cue, announced ahead, rules from its instant: a beacon lost at the change costs
         * nothing. Looked at FIRST: a measured cue announced while the master plays one without
         * click rules from its instant too, not from the next beacon. */
        const int64_t masterNow = SharedClock::toMasterUs(nowLocalUs);
        int64_t bar0 = tl.bar0Us; double beat = tl.beatUs; uint8_t num = tl.num, den = tl.den;
        out.changeUs = 0;
        if (tl.hasNext && masterNow >= tl.nextUs) {
            if (tl.nextBeatUs <= 0.0f) return false;   // the next cue is « without click »
            bar0 = tl.nextUs; beat = tl.nextBeatUs; num = tl.nextNum; den = tl.nextDen;
        }
        else {
            if (!tl.on || tl.beatUs <= 0.0f) return false;   // the master plays a cue without click
            if (tl.hasNext) out.changeUs = SharedClock::toLocalUs(tl.nextUs);
        }
        out.bar0Us = SharedClock::toLocalUs(bar0);
        out.beatUs = beat;
        out.num = num ? num : 4; out.den = den ? den : 4;
        out.master = true;
        return true;
    }
    if (!Cues::meterGrid(out.bar0Us, out.beatUs, out.num, out.den)) return false;
    out.master = false; out.changeUs = 0;
    return true;
}

}  // namespace Beat
