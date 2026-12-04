#pragma once
/* AVERAGE (MESURES §424) — Airwindows' Average (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a moving average of one to ten taps, the last one partial — the gentlest lowpass, with a
 * comb’s notches.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAverage {
  enum { P_TAPS, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][10];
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
    const float taps = s->p[P_TAPS]; (void)taps;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float f[10]; float gn = taps;
    for (int k = 0; k < 10; k++) { if (gn > 1.0f) { f[k] = 1.0f; gn -= 1.0f; } else { f[k] = gn; gn = 0.0f; } }
    for (int k = 0; k < 10; k++) f[k] /= taps < 1.0f ? 1.0f : taps;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* q = z.b[c];
        for (int k = 9; k > 0; k--) q[k] = q[k - 1];
        q[0] = x[c];
        float acc = 0.0f;
        for (int k = 0; k < 10; k++) acc += q[k] * f[k];
        x[c] = acc;
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
