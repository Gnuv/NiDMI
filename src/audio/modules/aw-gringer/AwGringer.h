#pragma once
/* GRINGER (MESURES §424) — Airwindows' Gringer (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a full-wave rectifier between two wide bandpasses: the sound an octave up, ring-like and
 * grainy.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGringer {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float inb[2][2], outb[2][2];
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
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float K = tanf(3.14159265f * 0.025f / overallscale);
    const float norm = 1.0f / (1.0f + K / 0.001f + K * K);
    const float a0 = K / 0.001f * norm, a2 = -a0;
    const float b1 = 2.0f * (K * K - 1.0f) * norm, b2 = (1.0f - K / 0.001f + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {sinf(l), sinf(r)};
      for (int c = 0; c < 2; c++) {
        float t = x[c] * a0 + z.inb[c][0];
        z.inb[c][0] = -(t * b1) + z.inb[c][1];
        z.inb[c][1] = x[c] * a2 - t * b2;
        x[c] = fabsf(t);
        t = x[c] * a0 + z.outb[c][0];
        z.outb[c][0] = -(t * b1) + z.outb[c][1];
        z.outb[c][1] = x[c] * a2 - t * b2;
        x[c] = t > 1.0f ? 1.0f : (t < -1.0f ? -1.0f : t);
        x[c] = asinf(x[c]);
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
