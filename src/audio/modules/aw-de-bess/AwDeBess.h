#pragma once
/* DEBESS (MESURES §420) — Airwindows' DeBess (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a de-esser that hears an « s » as slews of slews multiplied together — it leaves the rest
 * of the sound alone; « Écoute » plays only what it takes away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeBess {
  enum { P_INTENSE, P_SHARP, P_DEPTH, P_FILTER, P_SENSE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s[2][41], m[2][41]; float ratioA[2], ratioB[2], iirA[2], iirB[2]; bool flip;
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
    z.ratioA[0] = z.ratioA[1] = z.ratioB[0] = z.ratioB[1] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float detect(float x, float* s, float* m, int sharp, float intensity) {
    s[0] = x;
    for (int k = sharp; k > 0; k--) s[k] = s[k - 1];
    m[1] = (s[1] - s[2]) * ((s[1] - s[2]) / 1.3f);
    for (int k = sharp - 1; k > 1; k--) m[k] = (s[k] - s[k + 1]) * ((s[k - 1] - s[k]) / 1.3f);
    const float sh2 = (float)(sharp * sharp);
    float v = fabsf(m[1] - m[2]) * sh2;
    for (int k = sharp - 1; k > 0; k--) { const float mult = fabsf(m[k] - m[k + 1]) * sh2; if (mult < 1.0f) v *= mult; }
    v = 1.0f + intensity * intensity * v;
    return v > intensity ? intensity : v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float intense = s->p[P_INTENSE]; (void)intense;
    const float sharp = s->p[P_SHARP]; (void)sharp;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float filter = s->p[P_FILTER]; (void)filter;
    const float sense = s->p[P_SENSE]; (void)sense;
    const float intensity = powf(intense, 5.0f) * (8192.0f / overallscale);
    int sharpness = (int)(sharp * 40.0f); if (sharpness < 2) sharpness = 2;
    const float speed = 0.1f / (float)sharpness;
    const float dep = 1.0f / (depth + 0.0001f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      float sn[2] = {detect(l, z.s[0], z.m[0], sharpness, intensity), detect(r, z.s[1], z.m[1], sharpness, intensity)};
      for (int k = 0; k < 2; k++) {
        if (z.flip) {
          z.iirA[k] = z.iirA[k] * (1.0f - filter) + x[k] * filter;
          z.ratioA[k] = z.ratioA[k] * (1.0f - speed) + sn[k] * speed;
          if (z.ratioA[k] > dep) z.ratioA[k] = dep;
          if (z.ratioA[k] > 1.0f) x[k] = z.iirA[k] + (x[k] - z.iirA[k]) / z.ratioA[k];
        } else {
          z.iirB[k] = z.iirB[k] * (1.0f - filter) + x[k] * filter;
          z.ratioB[k] = z.ratioB[k] * (1.0f - speed) + sn[k] * speed;
          if (z.ratioB[k] > dep) z.ratioB[k] = dep;
          if (z.ratioA[k] > 1.0f) x[k] = z.iirB[k] + (x[k] - z.iirB[k]) / z.ratioB[k];
        }
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      if (sense > 0.49999f) { l = dryL - l; r = dryR - r; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
