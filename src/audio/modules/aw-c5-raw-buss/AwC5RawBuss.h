#pragma once
/* C5RAWBUSS (MESURES §425) — Airwindows' C5RawBuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the raw Console5 buss: the arcsine of the sum, its slope taken through a sine and summed back —
 * « center » lets the sum drift back to zero.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwC5RawBuss {
  enum { P_CENTER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastFX[2], lastS[2];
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
    const float center = s->p[P_CENTER]; (void)center;
    float centering = center * 0.5f; centering = 1.0f - centering * centering * centering * centering * centering;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
        v = asinf(v);
        float d = z.lastS[c] - v; z.lastS[c] = v;
        d = d > 1.57079633f ? 1.57079633f : (d < -1.57079633f ? -1.57079633f : d);
        v = z.lastFX[c] + sinf(d);
        z.lastFX[c] = v;
        if (centering < 1.0f) z.lastFX[c] *= centering;
        z.lastFX[c] = z.lastFX[c] > 1.0f ? 1.0f : (z.lastFX[c] < -1.0f ? -1.0f : z.lastFX[c]);
        x[c] = v;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
