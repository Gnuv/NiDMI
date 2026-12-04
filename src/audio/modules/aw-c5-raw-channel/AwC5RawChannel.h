#pragma once
/* C5RAWCHANNEL (MESURES §425) — Airwindows' C5RawChannel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the raw Console5 channel: the slope of each track through an arcsine, summed back, then a
 * sine — « center » lets it drift back to zero.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwC5RawChannel {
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
        float d = z.lastS[c] - x[c]; z.lastS[c] = x[c];
        d = d > 1.0f ? 1.0f : (d < -1.0f ? -1.0f : d);
        float v = z.lastFX[c] + asinf(d);
        z.lastFX[c] = v;
        if (centering < 1.0f) z.lastFX[c] *= centering;
        z.lastFX[c] = z.lastFX[c] > 1.0f ? 1.0f : (z.lastFX[c] < -1.0f ? -1.0f : z.lastFX[c]);
        v = v > 1.57079633f ? 1.57079633f : (v < -1.57079633f ? -1.57079633f : v);
        x[c] = sinf(v);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
