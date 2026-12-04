#pragma once
/* BITE (MESURES §424) — Airwindows' Bite (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a nine-sample window whose curvature, multiplied with itself, makes a sine « bite » added to
 * the middle sample — edge and grit on transients.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBite {
  enum { P_BITE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s[2][9];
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
    const float bite = s->p[P_BITE]; (void)bite;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float g = bite * 1.3f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* q = z.s[c];
        for (int k = 8; k > 0; k--) q[k] = q[k - 1];
        q[0] = x[c];
        float mA = q[0] - q[4], mB = q[8] - q[4], mC = q[2] - q[4], mD = q[6] - q[4];
        mA *= ((q[1] + q[2] + q[3]) / 3.0f - (q[0] + q[4]) / 2.0f) * g;
        mB *= ((q[5] + q[6] + q[7]) / 3.0f - (q[4] + q[8]) / 2.0f) * g;
        mC *= (q[3] - (q[2] + q[4]) / 2.0f) * g;
        mD *= (q[5] - (q[4] + q[6]) / 2.0f) * g;
        x[c] = q[4] + sinf(mA + mB + mC + mD) * 8.0f;
      }
      l = x[0] * output; r = x[1] * output;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
