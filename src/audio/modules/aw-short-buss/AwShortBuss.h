#pragma once
/* SHORTBUSS (MESURES §424) — Airwindows' ShortBuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a buss that tames the energy of its low end: a slow sine-folded memory of what the signal
 * did, pushed back into it — the knob says which way.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwShortBuss {
  enum { P_AMOUNT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float sb[2];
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
    const float amount = s->p[P_AMOUNT]; (void)amount;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float sbScale = amount * amount * amount * 0.001f / sqrtf(overallscale);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      l += (2.0f * l * l) * z.sb[0];
      z.sb[0] += (l - sinf(l)) * sbScale;
      z.sb[0] = sinf(z.sb[0] * 0.015625f) * 64.0f;
      r += (2.0f * r * r) * z.sb[1];
      z.sb[1] += (r - sinf(r)) * sbScale;
      z.sb[1] = sinf(z.sb[1] * 0.015625f) * 64.0f;
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
