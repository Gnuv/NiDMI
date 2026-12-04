#pragma once
/* BAXANDALL2 (MESURES §426) — Airwindows' Baxandall2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Baxandall2: a Baxandall tone control of interleaved biquads — the treble above a lowpass that rises
 * with its gain, the bass under one that falls with it, ±24 dB each.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBaxandall2 {
  enum { P_TREBLE, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float tr[2][2][9], ba[2][2][9]; bool flip; float tG, bG, tF, bF;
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
  static inline void lpCoef(float* b, float f, float q) {
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / q + K * K) * norm;
  }
  static inline float tdf2(float x, float* b) {
    const float y = (x * b[2]) + b[7];
    b[7] = (x * b[3]) - (y * b[5]) + b[8];
    b[8] = (x * b[4]) - (y * b[6]);
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float bass = s->p[P_BASS]; (void)bass;
    const float tGt = powf(10.0f, ((treble * 48.0f) - 24.0f) / 20.0f);
    float tF = (4410.0f * tGt) / s->rate; if (tF > 0.45f) tF = 0.45f;
    const float bGt = powf(10.0f, ((bass * 48.0f) - 24.0f) / 20.0f);
    float bF = (8820.0f * powf(10.0f, -((bass * 48.0f) - 24.0f) / 20.0f)) / s->rate; if (bF > 0.45f) bF = 0.45f;
    if (z.tF > 0.0f) {
      tF = tF > z.tF * 1.1f ? z.tF * 1.1f : (tF < z.tF / 1.1f ? z.tF / 1.1f : tF);
      bF = bF > z.bF * 1.1f ? z.bF * 1.1f : (bF < z.bF / 1.1f ? z.bF / 1.1f : bF);
    } else { z.tG = tGt; z.bG = bGt; }
    z.tF = tF; z.bF = bF;
    const float tG0 = z.tG, bG0 = z.bG; z.tG = tGt; z.bG = bGt;
    int n = 0;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) { lpCoef(z.tr[c][k], tF, 0.4f); lpCoef(z.ba[c][k], bF, 0.2f); }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float g = (float)(++n) / frames;
      const float tG = tG0 + (tGt - tG0) * g, bG = bG0 + (bGt - bG0) * g;
      float io[2] = {l, r};
      const int k = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        const float x = io[c];
        const float t = x - tdf2(x, z.tr[c][k]);
        const float b = tdf2(x, z.ba[c][k]);
        io[c] = (b * bG) + (t * tG);
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
