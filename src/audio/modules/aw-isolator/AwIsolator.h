#pragma once
/* ISOLATOR (MESURES §426) — Airwindows' Isolator (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: an isolator: a steep lowpass (three biquads inside a sine and its arcsine), the low band and
 * what lies above it mixed at will — shelves, or a crossover.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwIsolator {
  enum { P_FREQ, P_HIGH, P_LOW, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bq[3][15]; float fs;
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
  static inline void lpSet(float* b, float freq, float q) {
    b[0] = freq; b[1] = q;
    const float K = tanf(3.14159265f * b[0]); const float norm = 1.0f / (1.0f + K / b[1] + K * K);
    b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / b[1] + K * K) * norm;
  }
  static inline float df1(float x, float* b, int o) {
    const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
    b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y; return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float high = s->p[P_HIGH]; (void)high;
    const float low = s->p[P_LOW]; (void)low;
    bool bypass = (freq == 1.0f);
    if (high > 0.0f) bypass = false;
    if (low < 1.0f) bypass = false;
    float f = powf(freq, 2.0f * sqrtf(overallscale)) * 0.4999f; if (f < 0.001f) f = 0.001f;
    if (z.fs > 0.0f) { const float hi = z.fs * 1.1f, lo = z.fs / 1.1f; f = f > hi ? hi : (f < lo ? lo : f); }
    z.fs = f;
    lpSet(z.bq[0], f, 0.5f); lpSet(z.bq[1], f, 0.618033988749894848204586f); lpSet(z.bq[2], f, 1.618033988749894848204586f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = sinf(x[c]);
        for (int k = 0; k < 3; k++) v = df1(v, z.bq[k], c ? 11 : 7);
        v = asinf(v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v));
        x[c] = bypass ? d[c] : (v * low) + ((d[c] - v) * high);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
