#pragma once
/* BIQUADSTACK (MESURES §421) — Airwindows' BiquadStack (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a parametric EQ band out of three stacked band-pass biquads (a Butterworth cascade), in
 * parallel with the dry sound — « Niveau » below the middle cuts, above it boosts and drives the filters.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBiquadStack {
  enum { P_FREQ, P_LEVEL, P_RESO, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ca[10], cb[10]; float st[2][3][2]; bool started;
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
  static inline float bqsStage(float x, float a0, float b1, float b2, float nonlin, float* s) {
    float dis = fabsf(a0 * (1.0f + x * nonlin)); if (dis > 1.0f) dis = 1.0f;
    const float t = x * dis + s[0];
    s[0] = s[1] - t * b1;
    s[1] = x * -dis - t * b2;
    return t;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float level = s->p[P_LEVEL]; (void)level;
    const float reso = s->p[P_RESO]; (void)reso;
    for (int k = 0; k < 10; k++) z.ca[k] = z.cb[k];
    const float f = (powf(freq, 4.0f) * 19980.0f + 20.0f) / (float)s->rate;
    const float nonlin = level;
    float lv = nonlin * 2.0f - 1.0f; if (lv > 0.0f) lv *= 2.0f;
    z.cb[0] = lv;
    const float rr = (0.5f + nonlin * 0.5f + sqrtf(f)) - (1.0f - (1.0f - reso) * (1.0f - reso)) + 0.5f + nonlin * 0.5f;
    const float K = tanf(3.14159265f * f);
    const float qs[3] = {1.93185165f, 0.70710678f, 0.51763809f};
    for (int k = 0; k < 3; k++) {
      const float q = rr * qs[k];
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.cb[1 + 3 * k] = K / q * norm;
      z.cb[2 + 3 * k] = 2.0f * (K * K - 1.0f) * norm;
      z.cb[3 + 3 * k] = (1.0f - K / q + K * K) * norm;
    }
    if (!z.started) { for (int k = 0; k < 10; k++) z.ca[k] = z.cb[k]; z.started = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)(frames - 1 - i) / (float)frames;
      float c[10];
      for (int k = 0; k < 10; k++) c[k] = z.ca[k] * t + z.cb[k] * (1.0f - t);
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        float o = x[ch] * fabsf(c[0]);
        for (int k = 0; k < 3; k++) o = bqsStage(o, c[1 + 3 * k], c[2 + 3 * k], c[3 + 3 * k], nonlin, z.st[ch][k]);
        o *= c[0];
        if (c[0] > 1.0f) o *= c[0];
        x[ch] += o;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
