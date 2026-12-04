#pragma once
/* SINEW (MESURES §419) — Airwindows' Sinew (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a slew limiter that tightens toward full scale — its limit shrinks as the cosine of the
 * square of where the sound is.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSinew {
  enum { P_SINEW, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2];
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
  static inline float side(float x, float& last, float th) {
    float t = x;
    const float clamp = x - last;
    const float s = th * cosf(last * last);
    if (clamp > s) t = last + s;
    if (-clamp > s) t = last - s;
    last = t;
    if (last > 1.0f) last = 1.0f; if (last < -1.0f) last = -1.0f;
    return t;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float sinew = s->p[P_SINEW]; (void)sinew;
    const float u = 1.0f - sinew;
    const float th = u * u * u * u / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.last[0], th);
      r = side(r, z.last[1], th);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
