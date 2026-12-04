#pragma once
/* LOUD (MESURES §423) — Airwindows' Loud (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a slew clipper that gets louder by refusing to let a wave turn fast near the top: pushed by
 * « Boost », it fattens and distorts.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwLoud {
  enum { P_BOOST, P_OUTPUT, P_DRY_WET, P_COUNT };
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
  static inline float loudSide(float x, float& last, float os) {
    float clamp = x - last;
    if (clamp > 0.0f) { float v = -(x - 1.0f) * 1.2566108f; v = v < 0.0f ? 0.0f : (v > 3.141527f ? 3.141527f : v); v = sinf(v) * os; if (clamp > v) clamp = v; }
    if (clamp < 0.0f) { float v = (x + 1.0f) * 1.2566108f; v = v < 0.0f ? 0.0f : (v > 3.141527f ? 3.141527f : v); v = -sinf(v) * os; if (clamp < v) clamp = v; }
    last = last + clamp;
    return last;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float boost = s->p[P_BOOST]; (void)boost;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float b = powf(boost + 1.0f, 5.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      l = loudSide(l * b, z.last[0], overallscale);
      r = loudSide(r * b, z.last[1], overallscale);
      if (output < 1.0f) { l *= output; r *= output; }
      if (dry_wet < 1.0f) { l = dl * (1.0f - dry_wet) + l * dry_wet; r = dr * (1.0f - dry_wet) + r * dry_wet; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
