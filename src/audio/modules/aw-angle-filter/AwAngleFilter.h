#pragma once
/* ANGLEFILTER (MESURES §424) — Airwindows' AngleFilter (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a lowpass of up to 32 « angle » stages — each follows both the position and the slope of the
 * wave —, its cutoff bent by the level (hardness), a resonance, then a sine fold.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAngleFilter {
  enum { P_FREQ, P_HARD, P_RESO, P_POLES, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pos[2][32], ang[2][32];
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
    const float freq = s->p[P_FREQ]; (void)freq;
    const float hard = s->p[P_HARD]; (void)hard;
    const float reso = s->p[P_RESO]; (void)reso;
    const float poles = s->p[P_POLES]; (void)poles;
    const float primary = powf(freq, overallscale + 2.0f);
    float tertiary = primary + reso; if (tertiary > 1.0f) tertiary = 1.0f;
    const float stages = poles * 32.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c];
        for (int k = 0; k < stages; k++) {
          float FT = primary + fabsf(v) * (hard - 0.5f); if (FT < 0.0f) FT = 0.0f;
          const float FR = FT * (1.0f - tertiary) + tertiary;
          z.ang[c][k] = z.ang[c][k] * (1.0f - FT) + (v - z.pos[c][k]) * FT;
          v = (z.pos[c][k] + z.ang[c][k] * FT * FR) * (1.0f - FT) + v * FT;
          z.pos[c][k] = (z.pos[c][k] + z.ang[c][k] * FT * FR) * (1.0f - FT) + v * FT;
        }
        x[c] = sinf(v);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
