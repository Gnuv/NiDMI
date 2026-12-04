#pragma once
/* SHAPE (MESURES §419) — Airwindows' Shape (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a waveshaper between asin (« Forme » below the middle) and sin (above), with an offset
 * that makes it asymmetric; a fixed 25 kHz Butterworth low-pass before it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwShape {
  enum { P_SHAPE, P_NEG_POS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s1[2], s2[2];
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
  static inline void lowpass(float* c, float f, float q) {   // c: a0 a1 a2 b1 b2 (upstream's biquad[2..6])
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    c[0] = K * K * norm; c[1] = 2.0f * c[0]; c[2] = c[0];
    c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / q + K * K) * norm;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float shape = s->p[P_SHAPE]; (void)shape;
    const float neg_pos = s->p[P_NEG_POS]; (void)neg_pos;
    const float sh = -(shape * 2.0f - 1.0f);
    float gainstage = fabsf(sh) + 0.01f;
    const float offset = neg_pos * 2.0f - 1.0f;
    float postOffset = 0.0f;
    if (sh > 0.0f) { gainstage += 0.99f; postOffset = sinf(offset); }
    if (sh < 0.0f) postOffset = asinf(offset);
    float cutoff = 25000.0f / s->rate; if (cutoff > 0.49f) cutoff = 0.49f;
    float c[5]; lowpass(c, cutoff, 0.70710678f);
    const float amount = fabsf(sh);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int k = 0; k < 2; k++) {
        const float dry = x[k];
        const float o = x[k] * c[0] + z.s1[k];
        z.s1[k] = x[k] * c[1] - o * c[3] + z.s2[k];
        z.s2[k] = x[k] * c[2] - o * c[4];
        float v = o * gainstage + offset;
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        if (sh > 0.0f) v = sinf(v);
        if (sh < 0.0f) v = asinf(v);
        v -= postOffset;
        x[k] = v / gainstage * amount + dry * (1.0f - amount);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
