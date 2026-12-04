#pragma once
/* MACKITY (MESURES §419) — Airwindows' Mackity (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the input stage of a Mackie console — a DC trap, a 19.16 kHz low-pass, a fifth-power
 * saturation, a second low-pass and a second trap.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwMackity {
  enum { P_IN_TRIM, P_OUT_PAD, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iirAL, iirBL, iirAR, iirBR; float hA[2][4], hB[2][4];   // DF1 history: x1 x2 y1 y2, per side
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
  static inline float df1(const float* c, float* h, float x) {
    const float y = c[0] * x + c[1] * h[0] + c[2] * h[1] - c[3] * h[2] - c[4] * h[3];
    h[1] = h[0]; h[0] = x; h[3] = h[2]; h[2] = y;
    return y;
  }
  static inline float side(float x, float& iirA, float& iirB, float* hA, float* hB, const float* cA, const float* cB,
                           float amtA, float amtB, float inTrim, float outPad) {
    if (inTrim != 1.0f) x *= inTrim;
    iirA = iirA * (1.0f - amtA) + x * amtA; x -= iirA;
    x = df1(cA, hA, x);
    if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
    const float x2 = x * x; x -= x2 * x2 * x * 0.1768f;
    x = df1(cB, hB, x);
    iirB = iirB * (1.0f - amtB) + x * amtB; x -= iirB;
    if (outPad != 1.0f) x *= outPad;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float in_trim = s->p[P_IN_TRIM]; (void)in_trim;
    const float out_pad = s->p[P_OUT_PAD]; (void)out_pad;
    float inTrim = in_trim * 10.0f; inTrim *= inTrim;
    const float amtA = 0.001860867f / overallscale, amtB = 0.000287496f / overallscale;
    float cA[5], cB[5];
    lowpass(cA, 19160.0f / s->rate, 0.431684981684982f);
    lowpass(cB, 19160.0f / s->rate, 1.1582298f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.iirAL, z.iirBL, z.hA[0], z.hB[0], cA, cB, amtA, amtB, inTrim, out_pad);
      r = side(r, z.iirAR, z.iirBR, z.hA[1], z.hB[1], cA, cB, amtA, amtB, inTrim, out_pad);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
