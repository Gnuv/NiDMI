#pragma once
/* FLUTTER (MESURES §425) — Airwindows' Flutter (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the flutter of a tape transport: a short delay swept by a sine whose speed and depth wander to a
 * new random target each turn.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFlutter {
  enum { P_FLUTTER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dL[1002], dR[1002], rateof, sweep, nextmax; int gc; uint32_t seed;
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
    z.sweep = 3.14159265f; z.rateof = 0.5f; z.nextmax = 0.5f; z.seed = 2463534242u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float flutter = s->p[P_FLUTTER]; (void)flutter;
    const float depth = flutter * flutter * overallscale * 70.0f;
    const float trim = (0.0024f * flutter * flutter) / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gc < 0 || z.gc > 999) z.gc = 999;
      z.dL[z.gc] = l; z.dR[z.gc] = r;
      const float offset = depth + (depth * z.rateof * z.rateof * sinf(z.sweep));
      const float fl = floorf(offset), fr = offset - fl;
      int c0 = z.gc + (int)fl; while (c0 > 999) c0 -= 1000;
      int c1 = c0 + 1; if (c1 > 999) c1 -= 1000;
      l = z.dL[c0] * (1.0f - fr) + z.dL[c1] * fr;
      r = z.dR[c0] * (1.0f - fr) + z.dR[c1] * fr;
      z.rateof = (z.rateof * (1.0f - trim)) + (z.nextmax * trim);
      z.sweep += z.rateof * trim;
      if (z.sweep >= 6.28318531f) { z.sweep -= 3.14159265f; z.nextmax = 0.24f + rnd(z.seed) * 0.74f; }
      z.gc--;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
