#pragma once
/* PURESTAIR (MESURES §425) — Airwindows' PurestAir (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a treble booster (or cutter) that takes the highest highs a slew clamp would remove and adds them
 * back — less where they get harsh (limit).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestAir {
  enum { P_BOOST, P_LIMIT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last1[2], hw[2], hd[2], hdiff[2], diff[2], last[2], s1[2], s2[2], s3[2], apply[2];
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
    const float boost = s->p[P_BOOST]; (void)boost;
    const float limit = s->p[P_LIMIT]; (void)limit;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float applyTarget = boost;
    const float threshold = powf(1.0f - fabsf(applyTarget), 3.0f);
    if (applyTarget > 0.0f) applyTarget *= 3.0f;
    const float intensity = limit * limit * 5.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        z.hd[c] = z.hw[c] = (x[c] + z.last1[c]) / 2.0f;
        z.last1[c] = x[c];
        z.s3[c] = z.s2[c]; z.s2[c] = z.s1[c]; z.s1[c] = x[c];
        const float m1 = (z.s1[c] - z.s2[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
        const float m2 = (z.s2[c] - z.s3[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
        const float sense = fabsf((m1 - m2) * ((m1 - m2) / 1.3f)) * intensity;
        z.apply[c] += applyTarget - sense; z.apply[c] *= 0.5f;
        if (z.apply[c] < -1.0f) z.apply[c] = -1.0f;
        float clamp = z.hw[c] - z.hd[c];
        if (clamp > threshold) z.hw[c] = z.last[c] + threshold;
        if (-clamp > threshold) z.hw[c] = z.last[c] - threshold;
        z.last[c] = z.hw[c];
        clamp = x[c] - z.last[c];
        if (clamp > threshold) x[c] = z.last[c] + threshold;
        if (-clamp > threshold) x[c] = z.last[c] - threshold;
        z.last[c] = x[c];
        z.diff[c] = d[c] - x[c];
        z.hdiff[c] = z.hd[c] - z.hw[c];
        x[c] = d[c] + ((z.diff[c] + z.hdiff[c]) * z.apply[c]);
        if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
