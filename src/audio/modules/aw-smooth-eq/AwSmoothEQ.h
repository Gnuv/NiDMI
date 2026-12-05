#pragma once
/* SMOOTHEQ (MESURES §426) — Airwindows' SmoothEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: SmoothEQ: a three-band EQ split three times by Bessel lowpasses (two crossovers, each a cascade of three
 * biquads), the bands re-weighted after each split — gentle, phase-coherent shelving.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSmoothEQ {
  enum { P_HIGH, P_MID, P_LOW, P_XOVER_H, P_XOVER_L, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float k[6][5]; float m[6][2][2];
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
  // SmoothEQ: a lowpass TDF2 biquad (k: a0 a1 a2 b1 b2; m: s1 s2).
  static inline float lp2(const float* k, float* m, float x) {
    const float o = (x * k[0]) + m[0];
    m[0] = (x * k[1]) - (o * k[3]) + m[1];
    m[1] = (x * k[2]) - (o * k[4]);
    return o;
  }
  static inline void lpCoef(float* k, float f, float q) {
    if (f < 0.00025f) f = 0.00025f;
    if (f > 0.4999f) f = 0.4999f;
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high = s->p[P_HIGH]; (void)high;
    const float mid = s->p[P_MID]; (void)mid;
    const float low = s->p[P_LOW]; (void)low;
    const float xover_h = s->p[P_XOVER_H]; (void)xover_h;
    const float xover_l = s->p[P_XOVER_L]; (void)xover_l;
    const float tg = high * 2.0f, mg = mid * 2.0f, bg = low * 2.0f;
    const float fh = xover_h * xover_h * (0.25f / overallscale), fl = xover_l * xover_l * xover_l * xover_l * (0.25f / overallscale);
    static constexpr float MUL[3] = {1.9047076123f, 1.68916826762f, 1.60391912877f};
    static constexpr float Q[3] = {1.02331395383f, 0.611194546878f, 0.510317824749f};
    for (int i = 0; i < 3; i++) { lpCoef(z.k[i], fh * MUL[i], Q[i]); lpCoef(z.k[3 + i], fl * MUL[i], Q[i]); }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float t = io[c];
        for (int i = 0; i < 3; i++) {
          float m = lp2(z.k[i], z.m[i][c], t); t -= m;
          const float b = lp2(z.k[3 + i], z.m[3 + i][c], m); m -= b;
          t = (b * bg) + (m * mg) + (t * tg);
        }
        io[c] = t;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
