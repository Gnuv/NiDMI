#pragma once
/* DENSITY3 (MESURES §424) — Airwindows' Density3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Density as Taylor series: above 1 a sine saturation to the 11th power, below 1 a cosine
 * expansion that thins the sound, beyond 2 all of it — with a highpass before.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDensity3 {
  enum { P_DENSITY, P_HIGHPASS, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2];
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
  static inline float d3Alter(float x, float density) {
    float a = x;
    if (density > 1.0f) {
      a = x * density * 1.57079633f; a = a > 1.57079633f ? 1.57079633f : (a < -1.57079633f ? -1.57079633f : a);
      const float X = a * a; float t = a * X;
      a -= t / 6.0f; t *= X; a += t / 120.0f; t *= X; a -= t / 5040.0f; t *= X; a += t / 362880.0f; t *= X; a -= t / 39916800.0f;
    }
    if (density < 1.0f) {
      a = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
      const float pol = a; const float X = x * a; float t = X;
      a = t / 2.0f; t *= X; a -= t / 24.0f; t *= X; a += t / 720.0f; t *= X; a -= t / 40320.0f; t *= X; a += t / 3628800.0f;
      if (pol < 0.0f) a = -a;
    }
    if (density > 2.0f) return a;
    const float m = fabsf(density - 1.0f);
    return x * (1.0f - m) + a * m;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float density = s->p[P_DENSITY]; (void)density;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float iirAmount = highpass * highpass * highpass / overallscale;
    if (iirAmount == 0.0f) { z.iir[0] = z.iir[1] = 0.0f; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      z.iir[0] = z.iir[0] * (1.0f - iirAmount) + l * iirAmount; l -= z.iir[0];
      z.iir[1] = z.iir[1] * (1.0f - iirAmount) + r * iirAmount; r -= z.iir[1];
      l = d3Alter(l, density); r = d3Alter(r, density);
      l = dryL * (1.0f - dry_wet) + l * output * dry_wet;
      r = dryR * (1.0f - dry_wet) + r * output * dry_wet;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
