#pragma once
/* PURESTWARM2 (MESURES §425) — Airwindows' PurestWarm2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PurestWarm with a knob for each half of the wave: how far a sine bends the positive side, how
 * far the negative — after an ultrasonic lowpass.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestWarm2 {
  enum { P_POS, P_NEG, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float f[5], sL[2], sR[2];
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
  static inline float pw2(float x, const float* f, float* st, float pos, float neg) {
    const float y = x * f[0] + st[0];
    st[0] = x * f[1] - y * f[3] + st[1];
    st[1] = x * f[2] - y * f[4];
    x = y;
    if (x > 0.0f) x = (sinf(x * 1.57079634f * pos) / 1.57079634f) + (x * (1.0f - pos));
    if (x < 0.0f) x = (sinf(x * 1.57079634f * neg) / 1.57079634f) + (x * (1.0f - neg));
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float pos = s->p[P_POS]; (void)pos;
    const float neg = s->p[P_NEG]; (void)neg;
    { float cutoff = 25000.0f / s->rate; if (cutoff > 0.49f) cutoff = 0.49f;
      const float K = tanf(3.14159265f * cutoff); const float q = 0.70710678f; const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = pw2(l, z.f, z.sL, pos, neg); r = pw2(r, z.f, z.sR, pos, neg);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
