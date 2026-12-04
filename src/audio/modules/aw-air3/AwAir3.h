#pragma once
/* AIR3 (MESURES §425) — Airwindows' Air3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the air of a sound and its ground, apart: a predictor of the slope and its changes takes out the
 * highest highs (air), the rest is the ground — each with its own gain.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAir3 {
  enum { P_AIR, P_GND, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float a[2][16];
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
  // Air3, a[] as upstream: 0 pvA1, 1 pvS1, 2 accS1, 3 acc2S1, 4 pvA2, 5 pvS2, 6 accS2, 7 acc2S2, 8 pvA3, 9 pvS3, 10 accS3,
  // 11 pvA4, 12 pvS4, 13 gndavg, 14 outA, 15 gainA.
  static inline float air3(float dry, float* a, float os, float airGain, float gndGain) {
    a[12] = a[11] - a[8]; a[9] = a[8] - a[4]; a[5] = a[4] - a[0]; a[1] = a[0] - dry;
    a[10] = a[12] - a[9]; a[6] = a[9] - a[5]; a[2] = a[5] - a[1];
    a[7] = a[10] - a[6]; a[3] = a[6] - a[2];
    a[14] = -(a[0] + a[9] + a[7] - ((a[7] + a[3]) * 0.5f));
    a[15] *= 0.5f; a[15] += fabsf(dry - a[14]) * 0.5f;
    const float lim = 0.3f * sqrtf(os); if (a[15] > lim) a[15] = lim;
    a[11] = a[8]; a[8] = a[4]; a[4] = a[0];
    a[0] = (a[15] * a[14]) + dry;
    float gnd = dry - ((a[14] * 0.5f) + (dry * (0.457f - (0.017f * os))));
    const float t = (gnd + a[13]) * 0.5f; a[13] = gnd; gnd = t;
    return ((dry - gnd) * airGain) + (gnd * gndGain);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float air = s->p[P_AIR]; (void)air;
    const float gnd = s->p[P_GND]; (void)gnd;
    float airGain = air * 2.0f; if (airGain > 1.0f) airGain = powf(airGain, 3.0f + sqrtf(overallscale));
    const float gndGain = gnd * 2.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = air3(l, z.a[0], overallscale, airGain, gndGain);
      r = air3(r, z.a[1], overallscale, airGain, gndGain);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
