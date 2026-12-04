#pragma once
/* DEREZ3 (MESURES §425) — Airwindows' DeRez3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a bitcrusher and sample-rate reducer whose held samples are joined back by a Bezier curve —
 * crunch without the harsh steps.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeRez3 {
  enum { P_RATE, P_REZ, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float rA, rB, bA, bB, wA, wB, bz[2][3], cycle;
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
    z.rA = z.rB = z.bA = z.bB = z.wA = z.wB = 1.0f; z.cycle = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float rate = s->p[P_RATE]; (void)rate;
    const float rez = s->p[P_REZ]; (void)rez;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    z.rA = z.rB; z.rB = (rate * rate * rate) / overallscale;
    z.bA = z.bB; z.bB = (rez * 15.0f) + 1.0f;
    z.wA = z.wB; z.wB = dry_wet * 2.0f;
    int drn = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)drn-- / (float)frames;
      float rz = z.rA * t + z.rB * (1.0f - t); const float bit = z.bA * t + z.bB * (1.0f - t);
      float wet = z.wA * t + z.wB * (1.0f - t);
      if (rz < 0.0005f) rz = 0.0005f;
      const float bitFactor = exp2f(bit);
      float dry = 2.0f - wet;
      wet = wet > 1.0f ? 1.0f : (wet < 0.0f ? 0.0f : wet); dry = dry > 1.0f ? 1.0f : (dry < 0.0f ? 0.0f : dry);
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) x[c] = floorf(x[c] * bitFactor + (0.5f / bitFactor)) / bitFactor;
      z.cycle += rz;
      if (z.cycle > 1.0f) {
        z.cycle -= 1.0f;
        for (int c = 0; c < 2; c++) { z.bz[c][2] = z.bz[c][1]; z.bz[c][1] = z.bz[c][0]; z.bz[c][0] = x[c]; }
      }
      for (int c = 0; c < 2; c++) {
        const float* b = z.bz[c]; const float cy = z.cycle;
        const float CB = (b[2] * (1.0f - cy)) + (b[1] * cy);
        const float BA = (b[1] * (1.0f - cy)) + (b[0] * cy);
        const float CBA = (b[1] + (CB * (1.0f - cy)) + (BA * cy)) * 0.5f;
        x[c] = (wet * CBA) + (dry * d[c]);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
