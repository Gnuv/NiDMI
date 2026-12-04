#pragma once
/* TAPEBIAS (MESURES §423) — Airwindows' TapeBias (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the bias of a tape machine: under-biased, the signal sticks to where it was; over-biased, nine
 * golden-ratio slew limits round its highs.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTapeBias {
  enum { P_BIAS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float g[27];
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
    const float bias = s->p[P_BIAS]; (void)bias;
    float under = bias * bias * bias * bias * 0.25f / overallscale;
    float over = powf(1.0f - bias, 3.0f) / overallscale;
    if (bias > 0.0f) under = 0.0f;
    if (bias < 0.0f) over = 1.0f / overallscale;
    for (int k = 8; k >= 0; k--) { z.g[k * 3 + 2] = over; over *= 1.618033988749894848f; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      for (int x = 0; x < 27; x += 3) {
        if (under > 0.0f) {
          float st = fabsf(l - z.g[x] / 0.975f) / under;
          if (st < 1.0f) l = l * st + (z.g[x] / 0.975f) * (1.0f - st);
          st = fabsf(r - z.g[x + 1] / 0.975f) / under;
          if (st < 1.0f) r = r * st + (z.g[x + 1] / 0.975f) * (1.0f - st);
        }
        if (l - z.g[x] > z.g[x + 2]) l = z.g[x] + z.g[x + 2];
        if (-(l - z.g[x]) > z.g[x + 2]) l = z.g[x] - z.g[x + 2];
        z.g[x] = l * 0.975f;
        if (r - z.g[x + 1] > z.g[x + 2]) r = z.g[x + 1] + z.g[x + 2];
        if (-(r - z.g[x + 1]) > z.g[x + 2]) r = z.g[x + 1] - z.g[x + 2];
        z.g[x + 1] = r * 0.975f;
      }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
