#pragma once
/* ZOUTPUTSTAGE (MESURES §424) — Airwindows' ZOutputStage (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the output stage of the Z filters alone: a DC blocker, a 15.5 kHz lowpass, a fifth-power soft
 * clip, the lowpass again.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwZOutputStage {
  enum { P_INPUT, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2], e[2][4], f[2][4];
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
  static inline float zosBq(float x, float* s, float a0, float a1, float a2, float b1, float b2) {
    const float y = a0 * x + a1 * s[0] + a2 * s[1] - b1 * s[2] - b2 * s[3];
    s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y; return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float output = s->p[P_OUTPUT]; (void)output;
    float inTrim = input * 10.0f; inTrim *= inTrim; inTrim *= inTrim;
    const float iirAmountA = 0.00069f / overallscale;
    float fc = 15500.0f / (float)s->rate; if (fc > 0.49f) fc = 0.49f;
    const float K = tanf(3.14159265f * fc);
    const float norm = 1.0f / (1.0f + K / 0.935f + K * K);
    const float a0 = K * K * norm, a1 = 2.0f * a0, a2 = a0;
    const float b1 = 2.0f * (K * K - 1.0f) * norm, b2 = (1.0f - K / 0.935f + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c] * inTrim;
        z.iir[c] = z.iir[c] * (1.0f - iirAmountA) + v * iirAmountA;
        v -= z.iir[c];
        v = zosBq(v, z.e[c], a0, a1, a2, b1, b2);
        v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        v -= v * v * v * v * v * 0.1768f;
        v = zosBq(v, z.f[c], a0, a1, a2, b1, b2);
        x[c] = v * output;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
