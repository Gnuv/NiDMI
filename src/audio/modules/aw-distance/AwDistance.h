#pragma once
/* DISTANCE (MESURES §425) — Airwindows' Distance (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the sound of distance: highs that slew too fast are held back, then two lowpasses — far, the
 * further it softens.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDistance {
  enum { P_DISTANCE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastclamp[2], clamp[2], third[2], prev[2], last[2];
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
    const float distance = s->p[P_DISTANCE]; (void)distance;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float softslew = (powf(distance * 2.0f, 3.0f) * 12.0f) + 0.6f; softslew *= overallscale;
    const float filtercorrect = softslew / 2.0f, thirdfilter = softslew / 3.0f, levelcorrect = 1.0f + (softslew / 6.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        x[c] *= softslew;
        z.lastclamp[c] = z.clamp[c];
        z.clamp[c] = x[c] - z.last[c];
        float change = fabsf(z.clamp[c] - z.lastclamp[c]);
        const float postfilter = change + filtercorrect;
        if (change > 1.5707963267949f) change = 1.5707963267949f;
        float br = 1.0f - sinf(change); if (br < 0.0f) br = 0.0f;
        x[c] = z.last[c] + (z.clamp[c] * br);
        z.last[c] = x[c];
        x[c] /= softslew;
        x[c] += z.third[c] * thirdfilter; x[c] /= (thirdfilter + 1.0f);
        x[c] += z.prev[c] * postfilter; x[c] /= (postfilter + 1.0f);
        z.third[c] = z.prev[c]; z.prev[c] = x[c];
        x[c] *= levelcorrect;
        if (dry_wet < 1.0f) x[c] = d[c] * (1.0f - dry_wet) + x[c] * dry_wet;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
