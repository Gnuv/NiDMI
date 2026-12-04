#pragma once
/* EXCITER (MESURES §423) — Airwindows' Exciter (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: an exciter that subtracts a sine-folded band of highs — the edge of the top end, made brighter
 * by taking away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwExciter {
  enum { P_FREQ, P_EXCITE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][2];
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
    const float freq = s->p[P_FREQ]; (void)freq;
    const float excite = s->p[P_EXCITE]; (void)excite;
    const float f = (freq * 7000.0f + 8000.0f) / (float)s->rate;
    const float q = freq + excite + 0.7071f;
    const float boost = excite * excite * 16.0f;
    const float K = tanf(3.14159265f * (f > 0.49f ? 0.49f : f)), norm = 1.0f / (1.0f + K / q + K * K);
    float c[5]; c[0] = K / 0.7071f * norm; c[1] = 0.0f; c[2] = -c[0]; c[3] = 2.0f * (K * K - 1.0f) * norm; c[4] = (1.0f - K / q + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        float o = biq(x[ch], c, z.st[ch]) * boost;
        o = o > 3.14159265f ? 3.14159265f : (o < -3.14159265f ? -3.14159265f : o);
        o -= sinf(o);
        o *= boost;
        o = o > 3.14159265f ? 3.14159265f : (o < -3.14159265f ? -3.14159265f : o);
        x[ch] -= sinf(o);
        x[ch] = x[ch] > 1.0f ? 1.0f : (x[ch] < -1.0f ? -1.0f : x[ch]);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
