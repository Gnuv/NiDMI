#pragma once
/* REMAP (MESURES §423) — Airwindows' Remap (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: remaps loudness: takes a sine of the level back off the signal — a fattening that keeps peaks.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwRemap {
  enum { P_REMAP, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
    const float remap = s->p[P_REMAP]; (void)remap;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float drive = remap * 0.5f;
    const float gain = (drive + 0.2f) * 8.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float gt = fabsf(x[c]);
        const float br = sinf(gt * gain);
        gt = gt > 1.0f ? 1.0f : gt * gt;
        if (x[c] > 0.0f) x[c] -= br * gt * drive; else x[c] += br * gt * drive;
      }
      l = x[0]; r = x[1];
      if (output < 1.0f) { l *= output; r *= output; }
      if (dry_wet < 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
