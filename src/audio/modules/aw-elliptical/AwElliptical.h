#pragma once
/* ELLIPTICAL (MESURES §420) — Airwindows' Elliptical (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a high-pass on the SIDE only (mid/side): the lows become mono, as a vinyl cutting engineer
 * would want — « Pente » adds up to six more poles, the last ones far to the right.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwElliptical {
  enum { P_CUTOFF, P_SLOPE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[8]; bool flip;
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    float keep[P_COUNT]; memcpy(keep, s->p, sizeof keep);
    const float rate = s->rate;
    new (s) State();                     // the state from zero, then upstream's starting values
    memcpy(s->p, keep, sizeof keep); s->rate = rate;
    State& z = *s; (void)z;
    z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float cutoff = s->p[P_CUTOFF]; (void)cutoff;
    const float slope = s->p[P_SLOPE]; (void)slope;
    const float rangescale = 0.1f / overallscale;
    float cut = cutoff * cutoff * cutoff;
    float sl = slope * slope * slope * 6.0f;
    const float g = 0.618033988749894848f;
    float nw[8];
    nw[0] = nw[1] = nw[2] = cut * rangescale;
    for (int k = 3; k < 8; k++) { cut = cut * g + 0.00001f * (1.0f - g); nw[k] = cut * rangescale; }
    float poles[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (int k = 2; k < 8; k++) { poles[k] = sl > 1.0f ? 1.0f : sl; sl -= 1.0f; if (sl < 0.0f) sl = 0.0f; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float mid = l + r;
      float side = l - r;
      float temp = side, correction;
      if (z.flip) { z.iir[0] = z.iir[0] * (1.0f - nw[0]) + temp * nw[0]; temp -= z.iir[0]; correction = z.iir[0]; }
      else        { z.iir[1] = z.iir[1] * (1.0f - nw[1]) + temp * nw[1]; temp -= z.iir[1]; correction = z.iir[1]; }
      for (int k = 2; k < 8; k++) { z.iir[k] = z.iir[k] * (1.0f - nw[k]) + temp * nw[k]; temp -= z.iir[k]; }
      for (int k = 2; k < 8; k++) if (poles[k] > 0.0f) correction += z.iir[k] * poles[k];
      side -= correction;
      z.flip = !z.flip;
      l = (mid + side) * 0.5f;
      r = (mid - side) * 0.5f;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
