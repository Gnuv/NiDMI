#pragma once
/* BAXANDALL3 (MESURES §426) — Airwindows' Baxandall3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Baxandall3: a Baxandall tone control between a sine encode and its arcsine — Bessel biquads,
 * interleaved, an input gain before.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBaxandall3 {
  enum { P_INPUT, P_TREBLE, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float h[2][2][2], lo[2][2][2]; bool flip;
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
  static inline void besselLp(float* k, float f) {
    const float q = 0.57735026919f, K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
  }
  static inline float tdf2k(float x, const float* k, float* s) {
    const float y = x * k[0] + s[0];
    s[0] = x * k[1] - y * k[3] + s[1];
    s[1] = x * k[2] - y * k[4];
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float bass = s->p[P_BASS]; (void)bass;
    const float inG = powf(input * 2.0f, 2.0f), trG = powf(treble * 2.0f, 2.0f), baG = powf(bass * 2.0f, 2.0f);
    float trF = ((2000.0f * trG) + 200.0f) / s->rate; if (trF > 0.45f) trF = 0.45f;
    float baF = ((2000.0f * powf((1.0f - bass) * 2.0f, 2.0f)) + 200.0f) / s->rate; if (baF > 0.45f) baF = 0.45f;
    float kH[5], kL[5]; besselLp(kH, trF); besselLp(kL, baF);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      const int k = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        float x = io[c] * inG;
        x = sinf(x > 1.570796327f ? 1.570796327f : (x < -1.570796327f ? -1.570796327f : x));
        const float t = x - tdf2k(x, kH, z.h[c][k]);
        const float b = tdf2k(x, kL, z.lo[c][k]);
        x = (b * baG) + (t * trG);
        io[c] = asinf(x > 0.99999f ? 0.99999f : (x < -0.99999f ? -0.99999f : x));
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
