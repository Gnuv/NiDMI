#pragma once
/* SMOOTH (MESURES §426) — Airwindows' Smooth (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Smooth: five chained slew-sensitive gains per side — each ducks when the signal jumps from its last sample,
 * recovering at a rate set by « Lissage » — a de-harsher, with a makeup gain.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSmooth {
  enum { P_SMOOTH, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2][5], gain[2][5]; bool init;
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
  static inline float fmn(float a, float b) { return a < b ? a : b; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float smooth = s->p[P_SMOOTH]; (void)smooth;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float chase = smooth * smooth;
    const float makeup = (1.0f + (chase * 1.6f)) * output;
    const float ratio = chase * 24.0f;
    chase = (chase / overallscale) * 0.083f;
    if (!z.init) { for (int c = 0; c < 2; c++) for (int i = 0; i < 5; i++) z.gain[c][i] = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float dry = v;
        for (int i = 0; i < 5; i++) {
          float clamp = fabsf(v - z.last[c][i]);
          clamp = sinf(fmn(clamp * ratio, 1.57079633f));
          z.last[c][i] = v;
          z.gain[c][i] *= (1.0f - chase);
          z.gain[c][i] += (1.0f - clamp) * chase;
          if (z.gain[c][i] > 1.0f) z.gain[c][i] = 1.0f;
          v *= z.gain[c][i];
        }
        v *= makeup;
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
