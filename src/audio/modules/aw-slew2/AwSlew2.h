#pragma once
/* SLEW2 (MESURES §419) — Airwindows' Slew2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a slew clipper — the sound may only move so far per sample, checked at twice the rate
 * (an interpolated half-sample), its correction smoothed by an antialiasing stage.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSlew2 {
  enum { P_CLAMPING, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last3[2], last2[2], last1[2], a[2], b[2], prevDiff[2], last[2]; bool flip[2];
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
  static inline void slew(float& c, float& a, float& b, bool& flip) {
    const float decay = 0.915965594177219015f;   // Catalan's constant
    if (flip) { a *= decay; b *= decay; a += c; b -= c; c = a; }
    else { b *= decay; a *= decay; b += c; a -= c; c = b; }
    flip = !flip;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float clamping = s->p[P_CLAMPING]; (void)clamping;
    const float o2 = overallscale * 2.0f;
    const float u = 1.0f - clamping;
    const float threshold = u * u * u * u / o2;
    const float tweak = 0.0414213562373095f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int k = 0; k < 2; k++) {
        const float dry = x[k];
        const float halfDry = (x[k] + z.last1[k] + (-z.last2[k] + z.last3[k]) * tweak) / 2.0f;
        float half = halfDry;
        z.last3[k] = z.last2[k]; z.last2[k] = z.last1[k]; z.last1[k] = x[k];
        float clamp = half - halfDry;
        if (clamp > threshold) half = z.last[k] + threshold;
        if (-clamp > threshold) half = z.last[k] - threshold;
        z.last[k] = half;
        float c = half - halfDry;
        slew(c, z.a[k], z.b[k], z.flip[k]);
        const float halfDiff = c * 0.915965594177219015f;
        float v = x[k];
        clamp = v - z.last[k];
        if (clamp > threshold) v = z.last[k] + threshold;
        if (-clamp > threshold) v = z.last[k] - threshold;
        z.last[k] = v;
        c = v - dry;
        slew(c, z.a[k], z.b[k], z.flip[k]);
        const float diff = c * 0.915965594177219015f;
        x[k] = dry + (diff + halfDiff + z.prevDiff[k]) / 0.734f;
        z.prevDiff[k] = diff / 2.0f;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
