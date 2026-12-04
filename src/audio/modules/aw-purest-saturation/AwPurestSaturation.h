#pragma once
/* PURESTSATURATION (MESURES §423) — Airwindows' PurestSaturation (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a saturation from a Taylor series of the sine, powers of two only — the purest curve.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestSaturation {
  enum { P_INPUT, P_OUTPUT, P_COUNT };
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
  static inline float pureSat(float x) {
    x = x > 2.032610446872596f ? 2.032610446872596f : (x < -2.032610446872596f ? -2.032610446872596f : x);
    const float X = x * x; float t = x * X;
    x -= t * 0.125f; t *= X;
    x += t * 0.0078125f; t *= X;
    x -= t * 0.000244140625f; t *= X;
    x += t * 0.000003814697265625f; t *= X;
    x -= t * 0.0000000298023223876953125f;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float gain = input * 10.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = pureSat(l * gain); r = pureSat(r * gain);
      if (output < 1.0f) { l *= output; r *= output; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
