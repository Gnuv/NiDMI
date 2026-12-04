#pragma once
/* HIGHIMPACT (MESURES §426) — Airwindows' HighImpact (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: HighImpact: the Density sine saturation pushed, a sustain of its inverse, and a slew clamp that
 * tames the edges it makes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHighImpact {
  enum { P_IMPACT, P_LEVEL, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2];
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
    const float impact = s->p[P_IMPACT]; (void)impact;
    const float level = s->p[P_LEVEL]; (void)level;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float dens = impact * 5.0f; float frac = dens / 5.0f; while (frac > 1.0f) frac -= 1.0f;
    const float sus = 1.0f - (1.0f / (1.0f + (dens * impact)));
    const float thr = 1.25f - (dens / 5.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c]; float x = d;
        for (float count = dens; count > 1.0f; count -= 1.0f) {
          float b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
          b = sinf(b); x = x > 0.0f ? b : -b;
        }
        float b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
        b = dens > 0.0f ? sinf(b) : 1.0f - cosf(b);
        x = x > 0.0f ? (x * (1.0f - frac)) + (b * frac) : (x * (1.0f - frac)) - (b * frac);
        b = fabsf(x) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f;
        b = 1.0f - cosf(b);
        x = x > 0.0f ? (x * (1.0f - sus)) + (b * sus) : (x * (1.0f - sus)) - (b * sus);
        const float cl = x - z.last[c];
        if (cl > thr) x = z.last[c] + thr;
        if (-cl > thr) x = z.last[c] - thr;
        z.last[c] = x;
        if (level < 1.0f) x *= level;
        if (dry_wet < 1.0f) x = (d * (1.0f - dry_wet)) + (x * dry_wet);
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
