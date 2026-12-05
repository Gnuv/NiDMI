#pragma once
/* PAFNUTY2 (MESURES §426) — Airwindows' Pafnuty2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Pafnuty2: harmonics two to ten added by Chebyshev polynomials, each with its own signed amount, the sum blended
 * in (or out: « Mélange » is bipolar). The polynomials read the input clamped to ±1, where they are defined.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPafnuty2 {
  enum { P_H2, P_H3, P_H4, P_H5, P_H6, P_H7, P_H8, P_H9, P_H10, P_AMOUNT, P_COUNT };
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
    const float h2 = s->p[P_H2]; (void)h2;
    const float h3 = s->p[P_H3]; (void)h3;
    const float h4 = s->p[P_H4]; (void)h4;
    const float h5 = s->p[P_H5]; (void)h5;
    const float h6 = s->p[P_H6]; (void)h6;
    const float h7 = s->p[P_H7]; (void)h7;
    const float h8 = s->p[P_H8]; (void)h8;
    const float h9 = s->p[P_H9]; (void)h9;
    const float h10 = s->p[P_H10]; (void)h10;
    const float amount = s->p[P_AMOUNT]; (void)amount;
    float g[11];
    const float sc[11] = {0, 0, 1.0f, -0.60f, -0.60f, 0.45f, 0.45f, -0.38f, -0.38f, 0.35f, 0.35f};
    const float pv[11] = {0, 0, h2, h3, h4, h5, h6, h7, h8, h9, h10};
    for (int i = 2; i <= 10; i++) { const float v = ((pv[i] * 2.0f) - 1.0f) * sc[i]; g[i] = v * fabsf(v); }
    float amt = (amount * 2.0f) - 1.0f; amt = amt * fabsf(amt);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c]; if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
        const float p2 = x * x, p3 = p2 * x, p4 = p3 * x, p5 = p4 * x, p6 = p5 * x, p7 = p6 * x, p8 = p7 * x, p9 = p8 * x, p10 = p9 * x;
        float e = 0.0f;
        e += (2.0f * p2) * g[2];
        e += ((4.0f * p3) - (3.0f * x)) * g[3];
        e += ((8.0f * p4) - (8.0f * p2)) * g[4];
        e += ((16.0f * p5) - (20.0f * p3) + (5.0f * x)) * g[5];
        e += ((32.0f * p6) - (48.0f * p4) + (18.0f * p2)) * g[6];
        e += ((64.0f * p7) - (112.0f * p5) + (56.0f * p3) - (7.0f * x)) * g[7];
        e += ((128.0f * p8) - (256.0f * p6) + (160.0f * p4) - (32.0f * p2)) * g[8];
        e += ((256.0f * p9) - (576.0f * p7) + (432.0f * p5) - (120.0f * p3) + (9.0f * x)) * g[9];
        e += ((512.0f * p10) - (1280.0f * p8) + (1120.0f * p6) - (400.0f * p4) + (50.0f * p2)) * g[10];
        io[c] += e * amt;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
