#pragma once
/* HUGE (MESURES §425) — Airwindows' Huge (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a dirty distortion that is never too much: odd Chebyshev harmonics added to the sound, each
 * held back by a slew limiter — the more nasty, the more they get through.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHuge {
  enum { P_HUGE, P_NASTY, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float prev[2][6], lim[2][6], prevOut[2];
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
    for (int c = 0; c < 2; c++) for (int k = 0; k < 6; k++) z.lim[c][k] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // Huge: odd Chebyshev harmonics 3 to 13 of the input, each gated off by its own slew limiter, the higher ones
  // falling first.
  static inline float hgCheb(float x, float* prev, float* lim, float threshold, float attack, float release, float& prevOut) {
    const float x2 = x * x;
    const float p3 = x2 * x, p5 = p3 * x2, p7 = p5 * x2, p9 = p7 * x2, p11 = p9 * x2, p13 = p11 * x2;
    const float o[6] = {
      ((4.0f * p3) - (3.0f * x)) * -0.36f,
      ((16.0f * p5) - (20.0f * p3) + (5.0f * x)) * 0.2025f,
      ((64.0f * p7) - (112.0f * p5) + (56.0f * p3) - (7.0f * x)) * -0.1444f,
      ((256.0f * p9) - (576.0f * p7) + (432.0f * p5) - (120.0f * p3) + (9.0f * x)) * 0.1225f,
      ((1024.0f * p11) - (2816.0f * p9) + (2816.0f * p7) - (1232.0f * p5) + (220.0f * p3) - (11.0f * x)) * -0.1024f,
      ((4096.0f * p13) - (13312.0f * p11) + (16640.0f * p9) - (9984.0f * p7) + (2912.0f * p5) - (364.0f * p3) + (13.0f * x)) * 0.09f};
    for (int k = 0; k < 6; k++) {
      const float slew = fabsf(o[k] - prev[k]); prev[k] = o[k];
      if (slew < threshold) lim[k] += release; else lim[k] -= attack;
    }
    for (int k = 0; k < 6; k++) if (lim[k] > 1.0f) for (int j = 0; j <= k; j++) lim[j] = 1.0f;
    for (int k = 0; k < 6; k++) if (lim[k] < 0.0f) for (int j = k; j < 6; j++) lim[j] = 0.0f;
    float cheb = 0.0f;
    for (int k = 0; k < 6; k++) cheb += o[k] * lim[k];
    const float y = x + (cheb + prevOut) * 0.5f;
    prevOut = cheb;
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float huge = s->p[P_HUGE]; (void)huge;
    const float nasty = s->p[P_NASTY]; (void)nasty;
    const float threshold = (nasty * 0.05f) + 0.05f;
    const float attack = (threshold * 8.0f) / overallscale, release = attack;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = hgCheb(l * huge, z.prev[0], z.lim[0], threshold, attack, release, z.prevOut[0]);
      r = hgCheb(r * huge, z.prev[1], z.lim[1], threshold, attack, release, z.prevOut[1]);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
