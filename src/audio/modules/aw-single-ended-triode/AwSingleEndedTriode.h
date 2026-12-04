#pragma once
/* SINGLEENDEDTRIODE (MESURES §419) — Airwindows' SingleEndedTriode (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a single-ended triode (an asymmetric sine saturation) and class-AB / class-B crossover
 * distortions, each at its own amount.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSingleEndedTriode {
  enum { P_TRIODE, P_CLASS_AB, P_CLASS_B, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
  static inline float side(float x, float triode, float intensity, float soft, float hard, float wet, float postsine) {
    const float dry = x;
    if (triode > 0.0f) {
      x = x * intensity - 0.5f;
      float b = fabsf(x); if (b > 1.57079633f) b = 1.57079633f;
      b = sinf(b);
      x = x > 0.0f ? b : -b;
      x = (x + postsine) / intensity;
    }
    if (soft > 0.0f) {
      float b = fabsf(x);
      if (b > 0.0f) b -= soft * (b + sqrtf(b));
      if (b < 0.0f) b = 0.0f;
      x = x > 0.0f ? b : -b;
    }
    if (hard > 0.0f) {
      float b = fabsf(x) - hard;
      if (b < 0.0f) b = 0.0f;
      x = x > 0.0f ? b : -b;
    }
    return x * wet + dry * (1.0f - wet);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float triode = s->p[P_TRIODE]; (void)triode;
    const float class_ab = s->p[P_CLASS_AB]; (void)class_ab;
    const float class_b = s->p[P_CLASS_B]; (void)class_b;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float t = triode * triode * 8.0f;
    const float intensity = t + 0.001f;
    const float soft = class_ab * class_ab * class_ab / 8.0f;
    const float hard = powf(class_b, 7.0f) / 8.0f;
    const float postsine = 0.47942554f;   // sin(0.5)
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, t, intensity, soft, hard, dry_wet, postsine);
      r = side(r, t, intensity, soft, hard, dry_wet, postsine);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
