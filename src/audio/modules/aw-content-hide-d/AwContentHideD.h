#pragma once
/* CONTENTHIDED (MESURES §423) — Airwindows' ContentHideD (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: hides the content now and then: a short duck to silence every two to three seconds, at
 * random — for demos that must not be ripped.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwContentHideD {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float timer; uint32_t seed;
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
    z.seed = 0x9e3779b9u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;

    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float duck = 0.0f;
      z.timer -= 1.0f / overallscale;
      if (z.timer < 441.0f) duck = 1.0f - z.timer / 441.0f;
      if (z.timer > 44100.0f) duck = (z.timer - 44100.0f) / 441.0f;
      if (duck > 1.0f) duck = 1.0f;
      duck = sinf((1.0f - duck) * 1.57f);
      if (z.timer < 1.0f || z.timer > 441000.0f) {
        z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
        z.timer = 100000.0f * ((float)(z.seed >> 8) * (1.0f / 16777216.0f) + 2.0f);
      }
      l *= duck; r *= duck;
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
