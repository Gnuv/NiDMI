#pragma once
/* The pieces of the waveguide instruments, after the Synthesis ToolKit (STK, Perry R. Cook and Gary P. Scavone, its MIT-like
 * licence in ../winds/LICENSE), in single precision and with no allocation: a delay line read between its samples, the
 * one-pole and one-zero filters of a loss, a resonance, a DC blocker (ten times
 * lower than STK's, which sharpened the low notes), a line of breath, a vibrato.
 * STK's decays are written for 44,1 kHz: `Rate` brings them to the card's rate. */
#include <string.h>

#include "VoiceKit.h"

namespace wg {

/* A line of N samples (a power of two). As in STK, `tick` writes then reads `delay` samples back; `last` is what it gave. */
template <int N> struct Line {
  float b[N], delay, frac, last, ax, aA;
  int w, whole;
  void clear() { memset(b, 0, sizeof b); last = ax = 0.0f; w = 0; }
  void set(float d) { delay = kit::clamp(d, 0.0f, (float)(N - 4)); whole = (int)delay; frac = delay - (float)whole; }
  float tick(float x) {
    b[w] = x;
    const float a = b[(w - whole) & (N - 1)], c = b[(w - whole - 1) & (N - 1)];
    w = (w + 1) & (N - 1);
    return last = a + (c - a) * frac;
  }
  /* The same by an all-pass, that keeps the treble (Brass, the plucked strings): its fraction stays within 0.5 to 1.5. */
  void setAllpass(float d) {
    delay = kit::clamp(d, 0.5f, (float)(N - 4)); whole = (int)(delay - 0.5f); frac = delay - (float)whole; aA = (1.0f - frac) / (1.0f + frac);
  }
  float tickAllpass(float x) {
    b[w] = x;
    const float in = b[(w - whole) & (N - 1)], y = aA * (in - last) + ax;
    ax = in; w = (w + 1) & (N - 1);
    return last = y;
  }
  float tap(float d) const { const int i = (int)d; const float f = d - (float)i, a = b[(w - 1 - i) & (N - 1)], c = b[(w - 2 - i) & (N - 1)]; return a + (c - a) * f; }
};

struct OnePole {                                             // unity at DC, for a pole of 0 to 1
  float p, y;
  float tick(float x) { return y = (1.0f - p) * x + p * y; }
  /* How late it makes a tone of w radians a sample. */
  static float late(float p, float w) { return atan2f(p * sinf(w), 1.0f - p * cosf(w)) / w; }
};
struct Mean { float x; float tick(float v) { const float o = 0.5f * (v + x); x = v; return o; } };   // half a sample late
struct DcBlock { float x, y; void clear() { x = y = 0.0f; } float tick(float v) { y = v - x + 0.999f * y; x = v; return y; } };
struct Resonance {                                           // a pair of poles, with zeros at 0 and half the rate if `flat`
  float a1, a2, b0, x1, x2, y1, y2;
  void clear() { x1 = x2 = y1 = y2 = 0.0f; }
  void set(float f, float radius) { a2 = radius * radius; a1 = -2.0f * radius * cosf(6.2831853f * f); b0 = 0.5f - 0.5f * a2; }
  float flat(float x) { const float y = b0 * (x - x2) - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
  float open(float x) { const float y = x - a1 * y1 - a2 * y2; y2 = y1; y1 = y; return y; }
};
/* A straight line to a target, so many units a sample. */
struct Slope { float v, to, step; float tick() { if (v < to) { v += step; if (v > to) v = to; } else if (v > to) { v -= step; if (v < to) v = to; } return v; } };
struct Wobble { float t; float tick(float step) { t = kit::wrap(t + step); return kit::sinTurn(t); } };

struct Rate {
  float hz, k;                                               // k: how much a decay per sample counts here
  void at(int rate) { hz = (float)(rate > 0 ? rate : 48000); k = 44100.0f / hz; }
  float decay(float d) const { return d <= 0.0f ? 0.0f : (d >= 1.0f ? 1.0f : expf(k * logf(d))); }
};

}  // namespace wg
