#pragma once
/* DUBLY (MESURES §425) — Airwindows' Dubly (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the tape noise reduction as a color: the highs boosted through a µ-law curve before a sine
 * saturation, cut the same way after.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubly {
  enum { P_DUBLY, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA[2], iB[2];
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
  static inline float dbLog(float d) {
    if (d > 1.0f) d = 1.0f; if (d < -1.0f) d = -1.0f;
    if (d > 0.0f) return logf(1.0f + 255.0f * d) / 2.40823996531f;
    if (d < 0.0f) return -logf(1.0f - 255.0f * d) / 2.40823996531f;
    return 0.0f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dubly = s->p[P_DUBLY]; (void)dubly;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float a3 = dubly * dubly * dubly;
    const float dublyAmount = a3 * 0.16f, outlyAmount = a3 * 0.160618f, gain = outlyAmount + 1.0f;
    const float iirAmount = 0.4275f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        z.iA[c] = (z.iA[c] * (1.0f - iirAmount)) + (x[c] * iirAmount);
        x[c] += dbLog(x[c] - z.iA[c]) * dublyAmount;
        x[c] = sinf(x[c] * gain) / gain;
        z.iB[c] = (z.iB[c] * (1.0f - iirAmount)) + (x[c] * iirAmount);
        x[c] -= dbLog(x[c] - z.iB[c]) * outlyAmount;
        if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
