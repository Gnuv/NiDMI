#pragma once
/* SWEETWIDE (MESURES §423) — Airwindows' SweetWide (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: each channel shaped by the square root of the other’s level: wider, or narrower past the middle.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSweetWide {
  enum { P_SOAR, P_WIDTH, P_COUNT };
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
    const float soar = s->p[P_SOAR]; (void)soar;
    const float width = s->p[P_WIDTH]; (void)width;
    const float sr = 0.3f - soar * 0.3f;
    const float blend = -(width - 0.5f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float oL = 0.0f, oR = 0.0f;
      const float iL = fabsf(l) + sr * sr, iR = fabsf(r) + sr * sr;
      if (l > 0.0f) { oL = sqrtf(iR / iL) * iL - sr; if (oL < 0.0f) oL = 0.0f; }
      if (l < 0.0f) { oL = -sqrtf(iR / iL) * iL + sr; if (oL > 0.0f) oL = 0.0f; }
      if (r > 0.0f) { oR = sqrtf(iL / iR) * iR - sr; if (oR < 0.0f) oR = 0.0f; }
      if (r < 0.0f) { oR = -sqrtf(iL / iR) * iR + sr; if (oR > 0.0f) oR = 0.0f; }
      l = oL * blend + l * (1.0f - blend);
      r = oR * blend + r * (1.0f - blend);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
