#pragma once
/* BIQUADTRIPLE (MESURES §426) — Airwindows' BiquadTriple (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BiquadTriple: three biquads in series on a sine-shaped input, the arcsine after — Airwindows' filter as a
 * saturating stage; « Inv/Mélange » below 0 inverts the filtered part (lowpass into highpass). Its frequency
 * and Q move by a factor of 1.1 per block at most: jumped, the biquad diverged.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBiquadTriple {
  enum { P_TYPE, P_FREQ, P_Q, P_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s[3][2][2]; float fqS, qS;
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
    const float wet = s->p[P_WET]; (void)wet;
    float fq = ((freq * freq * freq * 0.9999f) + 0.0001f) * 0.499f; if (fq < 20.0f / s->rate) fq = 20.0f / s->rate;
    float q0 = (q * q * q * 29.99f) + 0.01f; if (q0 < 0.0001f) q0 = 0.0001f;
    if (z.fqS <= 0.0f) { z.fqS = fq; z.qS = q0; }
    else {
      fq = fq > z.fqS * 1.1f ? z.fqS * 1.1f : (fq < z.fqS / 1.1f ? z.fqS / 1.1f : fq); z.fqS = fq;
      q0 = q0 > z.qS * 1.1f ? z.qS * 1.1f : (q0 < z.qS / 1.1f ? z.qS / 1.1f : q0); z.qS = q0;
    }
    float k[5]; bqCoef(k, (int)lrintf(type), fq, q0);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      l = sinf(l); r = sinf(r);
      l = tdf2s(l, k, z.s[0][0]); r = tdf2s(r, k, z.s[0][1]);
      l = tdf2s(l, k, z.s[1][0]); r = tdf2s(r, k, z.s[1][1]);
      l = tdf2s(l, k, z.s[2][0]); r = tdf2s(r, k, z.s[2][1]);
      l = bqClampAsin(l); r = bqClampAsin(r);
      if (wet < 1.0f) { l = (l * wet) + (dl * (1.0f - fabsf(wet))); r = (r * wet) + (dr * (1.0f - fabsf(wet))); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
