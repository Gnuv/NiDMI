#pragma once
/* ZOOM (MESURES §424) — Airwindows' Zoom (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: zoom in: Density’s sine fattens the body; zoom out: the hottest peaks rise and the soft parts
 * fall back — up to five passes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwZoom {
  enum { P_AMOUNT, P_COUNT };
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
  static inline float zoomOne(float x, float zm) {
    if (zm > 0.0f) {
      float c = x * 1.57079633f; if (c > 1.57079633f) c = 1.57079633f; if (c < -1.57079633f) c = -1.57079633f;
      return x * (1.0f - zm) + sinf(c) * zm;
    }
    if (zm < 0.0f) {
      float f = fabsf(x) * 1.57079633f;
      f = f > 1.57079633f ? 1.0f : 1.0f - cosf(f);
      if (x > 0.0f) return x * (1.0f + zm) - f * zm * 1.57079633f;
      if (x < 0.0f) return x * (1.0f + zm) + f * zm * 1.57079633f;
    }
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float amount = s->p[P_AMOUNT]; (void)amount;
    float zm = amount;
    const float stages = fabsf(zm) * 4.0f + 1.0f;
    for (int k = 0; k < sqrtf(stages); k++) zm *= fabsf(zm);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      for (int k = 0; k < stages; k++) { l = zoomOne(l, zm); r = zoomOne(r, zm); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
