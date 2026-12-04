#pragma once
/* LOWPASS (MESURES §425) — Airwindows' Lowpass (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the simplest lowpass: one pole whose cutoff bends with the level — soft or hard.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwLowpass {
  enum { P_FREQ, P_TIGHT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA[2], iB[2]; bool flip;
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
    z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float tight = s->p[P_TIGHT]; (void)tight;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float iirAmount = ((freq * freq + freq) / 2.0f) / overallscale;
    float tt = tight;
    iirAmount += (iirAmount * tt * tt);
    if (tt > 0.0f) tt /= 1.5f; else tt /= 3.0f;
    if (iirAmount <= 0.0f) iirAmount = 0.0f; if (iirAmount > 1.0f) iirAmount = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float off = tt > 0.0f ? (1.0f - tt) + (fabsf(x[c]) * tt) : (1.0f + tt) + ((1.0f - fabsf(x[c])) * tt);
        off = off < 0.0f ? 0.0f : (off > 1.0f ? 1.0f : off);
        float& i = z.flip ? z.iA[c] : z.iB[c];
        i = (i * (1.0f - (off * iirAmount))) + (x[c] * (off * iirAmount));
        const float y = i;
        x[c] = dry_wet < 1.0f ? y * dry_wet + x[c] * (1.0f - dry_wet) : y;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
