#pragma once
/* AURA (MESURES §424) — Airwindows' Aura (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a « velocity » filter: the change of slope is averaged over up to twenty taps and fed back
 * through a momentum — a voicing that softens and rounds the highs.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAura {
  enum { P_VOICING, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][20], last[2], prevVel[2];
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
  static inline void tapWeights(float* f, int n, float gain, float div) {
    for (int k = 0; k < n; k++) { if (gain > 1.0f) { f[k] = 1.0f; gain -= 1.0f; } else { f[k] = gain; gain = 0.0f; } }
    if (div < 1.0f) div = 1.0f;
    for (int k = 0; k < n; k++) f[k] /= div;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float voicing = s->p[P_VOICING]; (void)voicing;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float w3 = dry_wet * dry_wet * dry_wet * 0.187859642462067f;
    const float scale = voicing * 10.0f;
    float gain = scale + w3; if (gain < 1.0f) gain = 1.0f;
    const float trim = voicing * (1.0f - w3);
    float f[20]; tapWeights(f, 20, gain, scale);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* q = z.b[c];
        float vel = z.last[c] - x[c];
        const float corr = z.prevVel[c] - vel;
        for (int k = 19; k > 0; k--) q[k] = q[k - 1];
        q[0] = corr;
        float acc = 0.0f;
        for (int k = 0; k < 20; k++) acc += q[k] * f[k];
        vel = z.prevVel[c] + acc;
        x[c] = z.last[c] + vel;
        z.last[c] = x[c];
        z.prevVel[c] = -vel * trim * trim;
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
