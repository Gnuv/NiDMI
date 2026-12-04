#pragma once
/* POCKEY2 (MESURES §426) — Airwindows' Pockey2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a 12-bit sampler’s grit: µ-law, the bits reduced, a sample-and-hold whose steps are blurred where
 * they jump.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPockey2 {
  enum { P_DE_FREQ, P_DE_REZ, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], held[2], prevHeld[2], position;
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
    const float de_freq = s->p[P_DE_FREQ]; (void)de_freq;
    const float de_rez = s->p[P_DE_REZ]; (void)de_rez;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const int freq = (int)floorf(de_freq * de_freq * de_freq * 32.0f * overallscale);
    const float rezFactor = (float)(int)exp2f(4.0f + (de_rez * 12.0f));
    const float log255 = logf(255.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      const bool hold = z.position < 1.0f;
      if (hold) z.position = (float)freq;
      for (int c = 0; c < 2; c++) {
        float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
        if (v > 0.0f) v = logf(1.0f + 255.0f * v) / log255; else if (v < 0.0f) v = -logf(1.0f - 255.0f * v) / log255;
        v *= rezFactor;
        v = v > 0.0f ? floorf(v) : -floorf(-v);
        v /= rezFactor;
        v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        if (v > 0.0f) v = (powf(256.0f, v) - 1.0f) / 255.0f; else if (v < 0.0f) v = -(powf(256.0f, -v) - 1.0f) / 255.0f;
        float blur = 0.618033988749894848204586f - (fabsf(v - z.last[c]) * overallscale); if (blur < 0.0f) blur = 0.0f;
        if (hold) z.held[c] = v;
        v = z.held[c];
        z.last[c] = d[c];
        v = (v * blur) + (z.prevHeld[c] * (1.0f - blur));
        z.prevHeld[c] = z.held[c];
        x[c] = dry_wet != 1.0f ? v * dry_wet + d[c] * (1.0f - dry_wet) : v;
      }
      z.position -= 1.0f;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
