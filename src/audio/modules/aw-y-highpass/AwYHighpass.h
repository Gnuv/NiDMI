#pragma once
/* YHIGHPASS (MESURES §426) — Airwindows' YHighpass (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: YHighpass: a highpass biquad between a power curve and its inverse — « ResEdge » pushing the resonance into the
 * edges —, a 20 kHz Butterworth around it, its coefficients glided across each block.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwYHighpass {
  enum { P_GAIN, P_FREQ, P_RESON8, P_RES_EDGE, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float kA[5], kB[5], pfA, pfB, itA, itB, otA, otB; bool init; float fA[2][2], bq[2][2], fB[2][2];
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
  // The Y filters: a 20 kHz Butterworth before and after, a biquad between a power curve and its inverse
  // (« ResEdge » the power: the resonance pushed into the edges).
  static inline float tdf2s(float x, const float* k, float* s) {
    const float y = x * k[0] + s[0];
    s[0] = x * k[1] - y * k[3] + s[1];
    s[1] = x * k[2] - y * k[4];
    return y;
  }
  static inline void yCoef(float* k, int kind, float f, float q) {
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    if (kind == 0) { k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; }
    if (kind == 1) { k[0] = norm; k[1] = -2.0f * k[0]; k[2] = k[0]; }
    if (kind == 2) { k[0] = K / q * norm; k[1] = 0.0f; k[2] = -k[0]; }
    k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
    if (kind == 3) { k[0] = (1.0f + K * K) * norm; k[1] = 2.0f * (K * K - 1.0f) * norm; k[2] = k[0]; k[3] = k[1]; }
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float gain = s->p[P_GAIN]; (void)gain;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float reson8 = s->p[P_RESON8]; (void)reson8;
    const float res_edge = s->p[P_RES_EDGE]; (void)res_edge;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float fq = powf(freq, 3.0f) * 20000.0f; if (fq < 15.0f) fq = 15.0f; fq /= s->rate;
    const float q = (reson8 * reson8 * 15.0f) + 0.5571f;
    for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i];
    z.pfA = z.pfB; z.itA = z.itB; z.otA = z.otB;
    yCoef(z.kB, 1, fq, q);
    z.pfB = powf(res_edge + 0.9f, 4.0f); z.itB = gain * 10.0f; z.otB = output;
    if (!z.init || !true) { for (int i = 0; i < 5; i++) z.kA[i] = z.kB[i]; z.pfA = z.pfB; z.itA = z.itB; z.otA = z.otB; z.init = true; }
    float fix[5]; yCoef(fix, 0, 20000.0f / s->rate, 0.7071f);
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      float k[5]; for (int i = 0; i < 5; i++) k[i] = (z.kA[i] * t) + (z.kB[i] * (1.0f - t));
      const float pf = (z.pfA * t) + (z.pfB * (1.0f - t)), it = (z.itA * t) + (z.itB * (1.0f - t)), ot = (z.otA * t) + (z.otB * (1.0f - t));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float x = tdf2s(d * it, fix, z.fA[c]);
        if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - powf(1.0f - x, pf);
        if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + powf(1.0f + x, pf);
        x = tdf2s(x, k, z.bq[c]);
        if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - powf(1.0f - x, 1.0f / pf);
        if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + powf(1.0f + x, 1.0f / pf);
        x = tdf2s(x * ot, fix, z.fB[c]);
        io[c] = dry_wet < 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
