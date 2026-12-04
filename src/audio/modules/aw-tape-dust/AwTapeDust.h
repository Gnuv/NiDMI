#pragma once
/* TAPEDUST (MESURES §419) — Airwindows' TapeDust (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the noise of tape dust — a random gain on the sound and a hiss that rises where the sound
 * stands still, its sign flipped every sample.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTapeDust {
  enum { P_DUST, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    uint32_t seed; bool flip;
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
    z.seed = 0x9E3779B9u; z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static inline float side(float x, uint32_t& seed, bool flip, float rRange, float rOffset, float xfuzz, float wet) {
    const float dry = x;
    float n = rnd(seed);
    const float depth = n * rRange + rOffset;
    const float f = (depth > 1.0f ? 1.0f : depth) / depth;
    n *= (1.0f - fabsf(x)) * xfuzz;      // |b[0] - b[1]|, b[1] never set upstream
    if (flip) n = -n;
    const float y = n + x * f;
    return wet < 1.0f ? y * wet + dry * (1.0f - wet) : y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dust = s->p[P_DUST]; (void)dust;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float rRange = dust * dust * 5.0f;
    const float xfuzz = rRange * 0.002f;
    const float rOffset = rRange * 0.4f + 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.seed, z.flip, rRange, rOffset, xfuzz, dry_wet);
      r = side(r, z.seed, z.flip, rRange, rOffset, xfuzz, dry_wet);
      z.flip = !z.flip;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
