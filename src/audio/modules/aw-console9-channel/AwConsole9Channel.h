#pragma once
/* CONSOLE9CHANNEL (MESURES §423) — Airwindows' Console9Channel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the summing of ConsoleX, channel side: pan and fader, then a golden-ratio curve the buss undoes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole9Channel {
  enum { P_PAN, P_FADER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float panA, panB, trimA, trimB;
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
    z.panA = z.panB = 0.5f; z.trimA = z.trimB = 0.5f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float con9Pan(float& a, float& b, float t, float& gl, float& gr) { const float p = a * t + b * (1.0f - t); gr = sinf(p); gl = sinf(1.57079633f - p); return p; }
  static inline float con9Gain(float a, float b, float t) {
    float g = a * t + b * (1.0f - t);
    if (g > 1.0f) g *= g;
    if (g < 1.0f) g = 1.0f - (1.0f - g) * (1.0f - g);
    return g;
  }
  static inline float con9Curve(float x, float k) {   // upstream: ∓expm1(log1p(∓x)·k), i.e. ±(1 − (1 − |x|)^k)
    if (x > 1.0f) return 1.0f;
    if (x < -1.0f) return -1.0f;
    if (x > 0.0f) return 1.0f - powf(1.0f - x, k);
    if (x < 0.0f) return powf(1.0f + x, k) - 1.0f;
    return 0.0f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float pan = s->p[P_PAN]; (void)pan;
    const float fader = s->p[P_FADER]; (void)fader;
    z.panA = z.panB; z.panB = pan * 1.57079633f;
    z.trimA = z.trimB; z.trimB = fader * 2.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)(frames - 1 - i) / (float)frames;
      float gl, gr; con9Pan(z.panA, z.panB, t, gl, gr);
      const float g = con9Gain(z.trimA, z.trimB, t) * 0.763932022500211f;
      l = con9Curve(l * gl * g * 0.618033988749895f, 1.618033988749895f);
      r = con9Curve(r * gr * g * 0.618033988749895f, 1.618033988749895f);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
