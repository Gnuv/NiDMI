#pragma once
/* POCKEY (MESURES §426) — Airwindows' Pockey (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Pockey: a lo-fi sampler — the signal µ-law encoded, quantized (« DeRez »), decoded, then sample-and-held at a
 * lower rate (« DeFreq ») with a slew that softens the steps. The quantizing loop of the original (up to
 * 4 096 subtractions a sample) is written as its closed form: a ceiling (a floor below zero) on the step.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPockey {
  enum { P_DEFREQ, P_DEREZ, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], held[2], soft[2], pos[2], fA, fB, rA, rB; bool init;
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
    const float defreq = s->p[P_DEFREQ]; (void)defreq;
    const float derez = s->p[P_DEREZ]; (void)derez;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float fMin = 0.08f / overallscale;
    z.fA = z.fB; z.fB = (powf(1.0f - defreq, 3.0f) * (0.6180339887f - fMin)) + fMin;
    z.rA = z.rB; z.rB = powf(derez * 0.6180339887f, 3.0f) + 0.000244140625f;
    if (!z.init) { z.fA = z.fB; z.rA = z.rB; z.init = true; }
    const float LN255 = 1.0f / logf(255.0f);
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      const float fr = (z.fA * t) + (z.fB * (1.0f - t)), rz = (z.rA * t) + (z.rB * (1.0f - t));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float v = d; if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        if (v > 0.0f) v = logf(1.0f + (255.0f * v)) * LN255; else if (v < 0.0f) v = -logf(1.0f - (255.0f * v)) * LN255;
        if (v > 0.0f) v = ceilf(v / rz) * rz; else if (v < 0.0f) v = floorf(v / rz) * rz;
        v *= (1.0f - rz);
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        if (v > 0.0f) v = (exp2f(8.0f * v) - 1.0f) / 255.0f; else if (v < 0.0f) v = -(exp2f(-8.0f * v) - 1.0f) / 255.0f;
        z.pos[c] += fr;
        float o = z.held[c];
        if (z.pos[c] > 1.0f) {
          z.pos[c] -= 1.0f;
          z.held[c] = (z.last[c] * z.pos[c]) + (v * (1.0f - z.pos[c]));
          o = (z.held[c] * (1.0f - z.pos[c])) + (o * z.pos[c]);
        }
        float slew = fabsf(o - z.soft[c]) * fr; if (slew > 0.5f) slew = 0.5f;
        v = (o * slew) + (z.soft[c] * (1.0f - slew));
        z.last[c] = d; z.soft[c] = o;
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
