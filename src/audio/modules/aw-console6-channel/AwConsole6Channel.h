#pragma once
/* CONSOLE6CHANNEL (MESURES §425) — Airwindows' Console6Channel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the Console6 channel: x(2 − x), a gentle bend clipped at ±1, its input trim glided across the
 * block.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole6Channel {
  enum { P_INPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float trimA, trimB;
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
    z.trimA = z.trimB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float c6c(float x) {
    if (x > 1.0f) return 1.0f; if (x > 0.0f) return x * (2.0f - x);
    if (x < -1.0f) return -1.0f; if (x < 0.0f) return x * (x + 2.0f); return x; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    z.trimA = z.trimB; z.trimB = input; int c6n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float c6t = (float)c6n-- / (float)frames;
      const float trim = z.trimA * c6t + z.trimB * (1.0f - c6t);
      l = c6c(l * trim); r = c6c(r * trim);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
