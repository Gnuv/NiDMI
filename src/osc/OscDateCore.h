#pragma once
/* WHEN A DATED OSC MESSAGE PLAYS (MESURES §527). No Arduino here: tested on the computer
 * (hardware/bench/osc/osc_date_test.sh of the app's repository).
 *
 * A network delays each message by its own amount. A sender that DATES its messages (OSC's bundles carry a
 * timetag) lets the receiver give the rhythm back — and no common clock is needed: what separates the sender's
 * date from the arrival is one constant (the two clocks) plus this message's journey; the smallest seen lately
 * is the constant plus the fastest journey. A message plays at its date + that smallest + the chosen delay:
 * every journey slower by less than the delay is hidden. */
#include <stdint.h>

namespace OscDate {

/* An NTP timetag (seconds, 32-bit fraction), in µs. 0 and 1 (« immediately ») carry no date. */
inline int64_t timetagUs(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v = v << 8 | p[i];
  if (v <= 1) return -1;
  return (int64_t)(v >> 32) * 1000000 + (int64_t)(((v & 0xffffffffu) * 1000000) >> 32);
}

/* A DATE ON THE SHARED CLOCK (MESURES §528): the seconds of a wall clock are past 3.9 billion (NTP, from 1900); a
 * Cuecast master's time counts from its start. Below 2^31 s, the timetag IS the master's time: the server dates
 * ahead, and every follower plays the message at that instant — no estimate, no delay added. */
inline bool onSharedClock(int64_t tagUs) { return tagUs > 0 && tagUs < (int64_t)2147483648LL * 1000000; }

class Sender {
 public:
  static constexpr int64_t WINDOW = 10000000;    // the smallest is taken over one to two of these: clocks drift
  static constexpr int64_t STEP   = 2000000;     // a date that far off the others: the sender's clock was set
  static constexpr int     KEPT   = 64;

  /* The local instant this message plays at, never before one already given: their order stays. */
  int64_t due(int64_t tagUs, int64_t arrivalUs, int64_t delayUs) {
    const int64_t d = arrivalUs - tagUs;
    if (!_heard || d < _base() - STEP || d > _base() + STEP) { _now = _before = d; _since = arrivalUs; _last = INT64_MIN; _heard = true; _n = 0; }
    if (arrivalUs - _since > WINDOW) { _before = arrivalUs - _since > 2 * WINDOW ? d : _now; _now = d; _since = arrivalUs; }
    if (d < _now) _now = d;
    const int64_t late = d - _base();
    _journey[_n++ % KEPT] = late > 6500000 ? 65000 : (uint16_t)(late / 100);
    int64_t at = tagUs + _base() + delayUs;
    if (at < _last) at = _last;
    _last = at;
    if (delayUs && at < arrivalUs) _missed++;
    _seen = arrivalUs;
    return at;
  }
  int64_t  seen() const { return _seen; }
  uint32_t missed() const { return _missed; }                    // came after its instant: played at once
  int      kept() const { return _n < (uint32_t)KEPT ? (int)_n : KEPT; }
  /* How much slower than the fastest the last journeys were, ms: `share` of them at most (0.95), 1 the worst. */
  float spreadMs(float share) const {
    uint16_t v[KEPT]; const int n = kept();
    if (!n) return 0;
    for (int i = 0; i < n; i++) {                                 // insertion: 64 at most, asked by a page
      int k = i; const uint16_t x = _journey[i];
      for (; k > 0 && v[k - 1] > x; k--) v[k] = v[k - 1];
      v[k] = x;
    }
    int i = (int)(share * n); if (i >= n) i = n - 1;
    return v[i] / 10.0f;
  }
 private:
  int64_t _base() const { return _now < _before ? _now : _before; }
  bool _heard = false;
  int64_t _now = 0, _before = 0, _since = 0, _last = INT64_MIN, _seen = 0;
  uint32_t _n = 0, _missed = 0;
  uint16_t _journey[KEPT] = {};
};

}  // namespace OscDate
