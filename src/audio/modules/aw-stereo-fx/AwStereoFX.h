#pragma once
/* STEREOFX (MESURES §424) — Airwindows' StereoFX (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a stereo widener: the side saturated louder by Density’s sine and sustained, its lows taken
 * out (« mono bass »), the middle squeezed.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwStereoFX {
  enum { P_WIDE, P_MONO_BASS, P_SQUISH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iirB;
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
    const float wide = s->p[P_WIDE]; (void)wide;
    const float mono_bass = s->p[P_MONO_BASS]; (void)mono_bass;
    const float squish = s->p[P_SQUISH]; (void)squish;
    const float density = wide * 2.4f;
    const float sustain = 1.0f - 1.0f / (1.0f + density / 7.0f);
    const float iirAmount = mono_bass * mono_bass * mono_bass / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float mid = l + r, side = l - r;
      float count = density, b;
      while (count > 1.0f) {
        b = fabsf(side) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b);
        side = side > 0.0f ? b : -b;
        count -= 1.0f;
      }
      b = fabsf(side) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b);
      if (side > 0.0f) side = side * (1.0f - count) + b * count; else side = side * (1.0f - count) - b * count;
      b = fabsf(side) * 1.57079633f; if (b > 1.57079633f) b = 1.57079633f; b = (1.0f - cosf(b)) * 3.141592653589793f;
      if (side > 0.0f) side = side * (1.0f - sustain) + b * sustain; else side = side * (1.0f - sustain) - b * sustain;
      float offset = 0.666666666666666f + (1.0f - fabsf(side)) * -0.33333333333333f;
      offset = offset < 0.0f ? 0.0f : (offset > 1.0f ? 1.0f : offset);
      z.iirB = z.iirB * (1.0f - offset * iirAmount) + side * (offset * iirAmount);
      side -= z.iirB;
      b = fabsf(mid) / 1.273239544735162f; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b) * 1.273239544735162f;
      if (mid > 0.0f) mid = mid * (1.0f - squish) + b * squish; else mid = mid * (1.0f - squish) - b * squish;
      l = (mid + side) / 2.0f; r = (mid - side) / 2.0f;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
