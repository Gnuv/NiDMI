#pragma once
/* COJONES (MESURES §423) — Airwindows' Cojones (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: splits a sound into its body, its breath and its « cojones » by averaged slews — three faders
 * for three textures of the same note.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCojones {
  enum { P_BREATHY, P_COJONES, P_BODY, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float stored[2][2], diff[2][6];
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
    const float breathy = s->p[P_BREATHY]; (void)breathy;
    const float cojones = s->p[P_COJONES]; (void)cojones;
    const float body = s->p[P_BODY]; (void)body;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;

    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* st = z.stored[c]; float* d = z.diff[c];
        const float in = x[c];
        st[1] = st[0]; st[0] = in;
        for (int k = 5; k > 0; k--) d[k] = d[k - 1];
        d[0] = st[0] - st[1];
        float av[5]; av[0] = d[0] + d[1];
        for (int k = 1; k < 5; k++) av[k] = av[k - 1] + d[k + 1];
        for (int k = 0; k < 5; k++) av[k] /= (float)(k + 2);
        float mA = d[0], mB = d[0];
        for (int k = 4; k >= 0; k--) if (fabsf(av[k]) < fabsf(mB)) { mA = mB; mB = av[k]; }
        st[0] = st[1] + (mA + mB) * 0.5f;
        x[c] = st[0] * body + ((in - st[0]) - av[1]) * cojones + av[1] * breathy;
      }
      if (output < 1.0f) { x[0] *= output; x[1] *= output; }
      if (dry_wet < 1.0f) { x[0] = x[0] * dry_wet + l * (1.0f - dry_wet); x[1] = x[1] * dry_wet + r * (1.0f - dry_wet); }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
