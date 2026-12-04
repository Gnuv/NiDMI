#pragma once
/* ACCELERATION2 (MESURES §424) — Airwindows' Acceleration2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: an acceleration limiter: where the slope of the wave changes fast (harsh, spitty highs), it
 * crossfades into a lowpassed copy — de-essing by curvature, then a 20 kHz smoothing.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAcceleration2 {
  enum { P_LIMIT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s[2][34], bqA[2][2], bqB[2][2];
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
  static inline float bqLp(float x, float* s, const float* c) {   // c: a0 a1 a2 b1 b2 — transposed direct form II
    const float y = x * c[0] + s[0];
    s[0] = x * c[1] - y * c[3] + s[1];
    s[1] = x * c[2] - y * c[4];
    return y;
  }
  static inline void bqLpSet(float* c, float fc, float q) {
    if (fc > 0.49f) fc = 0.49f;
    const float K = tanf(3.14159265f * fc), norm = 1.0f / (1.0f + K / q + K * K);
    c[0] = K * K * norm; c[1] = 2.0f * c[0]; c[2] = c[0];
    c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / q + K * K) * norm;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float limit = s->p[P_LIMIT]; (void)limit;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float intensity = limit * limit * limit * 32.0f;
    int spacing = (int)(1.73f * overallscale) + 1; if (spacing > 16) spacing = 16;
    float ca[5], cb[5];
    bqLpSet(ca, 20000.0f * (1.0f - limit * 0.618033988749894848f) / (float)s->rate, 0.7071f);
    bqLpSet(cb, 20000.0f / (float)s->rate, 0.7071f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float smooth = bqLp(x[c], z.bqA[c], ca);
        float* q = z.s[c];
        for (int k = spacing * 2; k >= 0; k--) q[k + 1] = q[k];
        q[0] = x[c];
        const float d1 = q[0] - q[spacing], d2 = q[spacing] - q[spacing * 2];
        const float m1 = d1 * fabsf(d1), m2 = d2 * fabsf(d2);
        float sense = intensity * intensity * fabsf(m1 - m2); if (sense > 1.0f) sense = 1.0f;
        float v = x[c] * (1.0f - sense) + smooth * sense;
        v = bqLp(v, z.bqB[c], cb);
        if (dry_wet < 1.0f) v = v * dry_wet + d[c] * (1.0f - dry_wet);
        x[c] = v;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
