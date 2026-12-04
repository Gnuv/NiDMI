#pragma once
/* COILS (MESURES §425) — Airwindows' Coils (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the saturation of a transformer’s core: a 600 Hz bandpass, and what lies outside it bent
 * through an offset sine — « core DC » sets the asymmetry.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCoils {
  enum { P_SATURATE, P_CORE_DC, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float fig[2][9];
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

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float saturate = s->p[P_SATURATE]; (void)saturate;
    const float core_dc = s->p[P_CORE_DC]; (void)core_dc;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float boost = 1.0f - saturate * saturate; if (boost < 0.001f) boost = 0.001f;
    const float sinOffset = sinf(core_dc);
    const float fq = 600.0f / s->rate, rq = 0.023f;
    const float K = tanf(3.14159265f * fq); const float norm = 1.0f / (1.0f + K / rq + K * K);
    const float a0 = K / rq * norm, a2 = -a0, b1 = 2.0f * (K * K - 1.0f) * norm, b2 = (1.0f - K / rq + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* f = z.fig[c];
        const float t = (x[c] * a0) + f[7];
        f[7] = -(t * b1) + f[8];
        f[8] = (x[c] * a2) - (t * b2);
        x[c] = t + ((sinf(((d[c] - t) / boost) + core_dc) - sinOffset) * boost);
        if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
