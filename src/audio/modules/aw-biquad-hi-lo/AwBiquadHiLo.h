#pragma once
/* BIQUADHILO (MESURES §426) — Airwindows' BiquadHiLo (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BiquadHiLo: a stacked highpass (20 to 350 Hz) and a stacked lowpass (20 kHz down to 3 kHz), each three
 * biquads of a sixth-order Butterworth; at 0 each is out of the path.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBiquadHiLo {
  enum { P_HIGHPASS, P_LOWPASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hs[3][2][2], ls[3][2][2];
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
  // The Biquad family: Airwindows' transposed direct form II biquad, shared coefficients, a state per channel.
  static inline float tdf2s(float x, const float* k, float* s) {
    const float y = x * k[0] + s[0];
    s[0] = x * k[1] - y * k[3] + s[1];
    s[1] = x * k[2] - y * k[4];
    return y;
  }
  static inline void bqCoef(float* k, int kind, float f, float q) {
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    if (kind == 0) { k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; }
    if (kind == 1) { k[0] = norm; k[1] = -2.0f * k[0]; k[2] = k[0]; }
    if (kind == 2) { k[0] = K / q * norm; k[1] = 0.0f; k[2] = -k[0]; }
    k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
    if (kind == 3) { k[0] = (1.0f + K * K) * norm; k[1] = 2.0f * (K * K - 1.0f) * norm; k[2] = k[0]; k[3] = k[1]; }
  }
  static inline float bqClampAsin(float x) { if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f; return asinf(x); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float lowpass = s->p[P_LOWPASS]; (void)lowpass;
    static constexpr float QS[3] = {1.93185165f, 0.70710678f, 0.51763809f};
    float hk[3][5], lk[3][5];
    const float hf = ((highpass * 330.0f) + 20.0f) / s->rate;
    float lf = ((powf(1.0f - lowpass, 2.0f) * 17000.0f) + 3000.0f) / s->rate; if (lf > 0.49f) lf = 0.49f;
    for (int i = 0; i < 3; i++) { bqCoef(hk[i], 1, hf, QS[i]); bqCoef(lk[i], 0, lf, QS[i]); }
    const bool hOn = highpass > 0.0f, lOn = lowpass > 0.0f;
    if (!hOn) memset(z.hs, 0, sizeof z.hs);
    if (!lOn) memset(z.ls, 0, sizeof z.ls);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (hOn) for (int i = 0; i < 3; i++) { l = tdf2s(l, hk[i], z.hs[i][0]); r = tdf2s(r, hk[i], z.hs[i][1]); }
      if (lOn) for (int i = 0; i < 3; i++) { l = tdf2s(l, lk[i], z.ls[i][0]); r = tdf2s(r, lk[i], z.ls[i][1]); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
