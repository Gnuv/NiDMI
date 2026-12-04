#pragma once
/* BIQUADNONLIN (MESURES §426) — Airwindows' BiquadNonLin (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BiquadNonLin: a lowpass or bandpass biquad whose input coefficient follows the signal (« NonLin »): louder
 * samples pass the filter differently, a filter that distorts; coefficients glided across each block.
 * « Inv/Mélange » below 0 adds the dry signal whole: lowpass into highpass, bandpass into notch.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBiquadNonLin {
  enum { P_TYPE, P_FREQ, P_Q, P_NONLIN, P_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float kA[5], kB[5]; bool init; float s[2][2];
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
    const float type = s->p[P_TYPE]; (void)type;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float q = s->p[P_Q]; (void)q;
    const float nonlin = s->p[P_NONLIN]; (void)nonlin;
    const float wet = s->p[P_WET]; (void)wet;
    const int kind = type >= 0.5f ? 2 : 0;
    float fq = ((freq * freq * freq * 0.9999f) + 0.0001f) * 0.499f; if (fq < 0.0001f) fq = 0.0001f;
    float q0 = (q * q * q * 29.99f) + 0.01f; if (q0 < 0.0001f) q0 = 0.0001f;
    const float nl = nonlin * nonlin;
    for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i];
    bqCoef(z.kB, kind, fq, q0);
    if (!z.init) { for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i]; z.init = true; }
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      float k[5]; for (int i = 0; i < 5; i++) k[i] = (z.kA[i] * t) + (z.kB[i] * (1.0f - t));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float x = io[c];
        float d0 = fabsf(k[0] * (1.0f + (x * nl))); if (d0 > 1.0f) d0 = 1.0f;
        const float kk[5] = {d0, k[1], kind == 2 ? -d0 : d0, k[3], k[4]};
        float y = tdf2s(x, kk, z.s[c]) * wet;
        y += wet > 0.0f ? x * (1.0f - wet) : x;
        io[c] = y;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
