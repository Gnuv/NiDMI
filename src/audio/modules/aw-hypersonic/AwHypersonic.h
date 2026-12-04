#pragma once
/* HYPERSONIC (MESURES §424) — Airwindows' Hypersonic (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a fourteenth-order Butterworth lowpass at 25 kHz (or just under Nyquist), seven biquads.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHypersonic {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][7][2];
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
  static inline float biq(float x, const float* c, float* s) {   // transposed direct form 2: c = a0 a1 a2 b1 b2
    const float o = x * c[0] + s[0];
    s[0] = x * c[1] - o * c[3] + s[1];
    s[1] = x * c[2] - o * c[4];
    return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static constexpr float kQ[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    float f = 25000.0f / (float)s->rate; if (f > 0.49f) f = 0.49f;
    const float K = tanf(3.14159265f * f);
    float cc[7][5];
    for (int k = 0; k < 7; k++) {
      const float norm = 1.0f / (1.0f + K / kQ[k] + K * K);
      cc[k][0] = K * K * norm; cc[k][1] = 2.0f * cc[k][0]; cc[k][2] = cc[k][0];
      cc[k][3] = 2.0f * (K * K - 1.0f) * norm; cc[k][4] = (1.0f - K / kQ[k] + K * K) * norm;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      for (int k = 0; k < 7; k++) { l = biq(l, cc[k], z.st[0][k]); r = biq(r, cc[k], z.st[1][k]); }
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
