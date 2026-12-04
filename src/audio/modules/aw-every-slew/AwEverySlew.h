#pragma once
/* EVERYSLEW (MESURES §424) — Airwindows' EverySlew (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ten golden-ratio slew limiters in a row, each with a « halo » that lets it overshoot a little —
 * a highpass by its inverse.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwEverySlew {
  enum { P_SLEW, P_DEPTH, P_HALO, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float g[50];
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

  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float slew = s->p[P_SLEW]; (void)slew;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float halo = s->p[P_HALO]; (void)halo;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    float src = powf(1.0f - slew, 4.0f) / overallscale;
    int stages = (int)((1.0f - depth) * 9.99f) * 5;
    for (int k = 9; k >= 0; k--) { z.g[k * 5 + 4] = src; src *= 1.618033988749894848f; }
    const float wet = inv_wet;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      for (int x = stages; x < 50; x += 5) {
        if (((l - z.g[x]) - ((z.g[x] - z.g[x + 2]) * 0.618033988749894848f)) > z.g[x + 4])
          l = (z.g[x] - ((z.g[x] - z.g[x + 2]) * halo)) + (z.g[x + 4] * (1.0f - halo));
        if (-((l - z.g[x]) - ((z.g[x] - z.g[x + 2]) * 0.618033988749894848f)) > z.g[x + 4])
          l = (z.g[x] - ((z.g[x] - z.g[x + 2]) * halo * 0.78f)) - (z.g[x + 4] * (1.0f - (halo * 0.78f)));
        z.g[x + 2] = z.g[x] * (1.0f - halo);
        z.g[x] = l;
        if (((r - z.g[x + 1]) - ((z.g[x + 1] - z.g[x + 3]) * 0.618033988749894848f)) > z.g[x + 4])
          r = (z.g[x + 1] - ((z.g[x + 1] - z.g[x + 3]) * halo)) + (z.g[x + 4] * (1.0f - halo));
        if (-((r - z.g[x + 1]) - ((z.g[x + 1] - z.g[x + 3]) * 0.618033988749894848f)) > z.g[x + 4])
          r = (z.g[x + 1] - ((z.g[x + 1] - z.g[x + 3]) * halo * 0.78f)) - (z.g[x + 4] * (1.0f - (halo * 0.78f)));
        z.g[x + 3] = z.g[x + 1] * (1.0f - halo);
        z.g[x + 1] = r;
      }
      l = l * wet + dryL * dry; r = r * wet + dryR * dry;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
