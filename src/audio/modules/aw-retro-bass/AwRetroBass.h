#pragma once
/* RETROBASS (MESURES §419) — Airwindows' RetroBass (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a retro bass — the sound saturated by its own low-passed self (a cubic, its aliasing
 * corrected by derivatives: « BIP »), then that low end taken back out.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwRetroBass {
  enum { P_FREQ, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float rb[2]; float d[2][4], pd[2][4];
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
  static inline float side(float x, float& rb, float* d, float* p, float amount) {
    rb = rb * (1.0f - amount) + x * amount;
    if (fabsf(rb) > 1.18e-37f) {
      const float delta = x;
      x *= rb * 0.96f;
      x = (x * x) * -0.166666666666666f * (x * x) + x;
      x /= rb * 0.96f;
      d[0] = delta - x;
      d[1] = p[0] - d[0]; p[0] = d[0];
      d[2] = p[1] - d[1]; p[1] = d[1];
      d[3] = p[2] - d[2]; p[2] = d[2];
      const float e = p[3] - d[3]; p[3] = d[3];
      x *= 1.0f + fabsf(d[2]) * 0.0618f + fabsf(d[3]) * -0.05982f + fabsf(e) * 0.0206f;
    }
    return x - rb * 0.92f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float amount = (freq * 0.5f) * (freq * 0.5f) / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.rb[0], z.d[0], z.pd[0], amount);
      r = side(r, z.rb[1], z.d[1], z.pd[1], amount);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
