#pragma once
/* DUBSUB2 (MESURES §420) — Airwindows' DubSub2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the head bump of a tape machine alone: a self-limiting low resonance through two band-passes —
 * a warm sub swell under the sound.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubSub2 {
  enum { P_BUMP, P_FREQ, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bump[2]; float sA[2][2], sB[2][2];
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
    const float bump = s->p[P_BUMP]; (void)bump;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float drive = bump * 0.1f / overallscale;
    const float soft = 0.0618f / sqrtf(overallscale);
    const float reso = 0.618033988749894848f;
    float a0[2], b1[2], b2[2];
    const float fr[2] = {freq / (float)s->rate, freq / (float)s->rate * 0.9375f};
    for (int k = 0; k < 2; k++) {
      const float K = tanf(3.14159265f * fr[k]);
      const float norm = 1.0f / (1.0f + K / reso + K * K);
      a0[k] = K / reso * norm;
      b1[k] = 2.0f * (K * K - 1.0f) * norm;
      b2[k] = (1.0f - K / reso + K * K) * norm;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        z.bump[c] += x[c] * drive;
        z.bump[c] -= z.bump[c] * z.bump[c] * z.bump[c] * soft;
        const float h = z.bump[c];
        const float y1 = h * a0[0] + z.sA[c][0];
        z.sA[c][0] = -(y1 * b1[0]) + z.sA[c][1];
        z.sA[c][1] = -h * a0[0] - y1 * b2[0];
        const float y2 = y1 * a0[1] + z.sB[c][0];
        z.sB[c][0] = -(y2 * b1[1]) + z.sB[c][1];
        z.sB[c][1] = -y1 * a0[1] - y2 * b2[1];
        x[c] = y2 * dry_wet + x[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
