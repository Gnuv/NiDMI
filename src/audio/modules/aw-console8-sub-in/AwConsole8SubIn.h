#pragma once
/* CONSOLE8SUBIN (MESURES §426) — Airwindows' Console8SubIn (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the input of a Console8 submix: a DC blocker, a soft clip of the second difference, an ultrasonic lowpass, the Console8 decode.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole8SubIn {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA[2], iB[2], soft[2][11], f[5], s1[2], s2[2];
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
  // Console8 channel in/hype: a DC blocker that follows the level, a "soft" second difference over the last 44.1 kHz
  // samples, a fixed 24 kHz lowpass (TDF2, only above 49 kHz).
  static inline float c8Fix(float x, const float* f, float& s1, float& s2) {
    const float y = x * f[0] + s1;
    s1 = x * f[1] - y * f[3] + s2;
    s2 = x * f[2] - y * f[4];
    return y;
  }
  static inline void c8Push(float* s, float x, int ce) {
    if (ce == 4) { s[8] = s[7]; s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3]; s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; }
    if (ce == 2) { s[8] = s[6]; s[6] = s[4]; s[4] = s[2]; s[2] = s[0]; }
    if (ce == 1) { s[8] = s[4]; s[4] = s[0]; }
    s[0] = x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const bool hsr = s->rate > 49000.0f;
    { const float K = tanf(3.14159265f * (24000.0f / s->rate)); const float q = 0.59435114f;
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }
    int ce = (int)floorf(overallscale); if (ce < 1) ce = 1; if (ce == 3) ce = 4; if (ce > 4) ce = 4;
    const float iirA = 12.66f / s->rate;
    for (int c = 0; c < 2; c++) { if (fabsf(z.iA[c]) < 1.18e-37f) z.iA[c] = 0.0f; if (fabsf(z.iB[c]) < 1.18e-37f) z.iB[c] = 0.0f; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c]; float x = d;
        z.iA[c] = (z.iA[c] * (1.0f - iirA)) + (x * iirA);
        const float iirB = fabsf(z.iA[c]) + 0.00001f;
        z.iB[c] = (z.iB[c] * (1.0f - iirB)) + (z.iA[c] * iirB);
        x -= z.iB[c];
        float* sf = z.soft[c];
        c8Push(sf, x, ce);
        sf[9] = ((sf[0] - sf[4]) - (sf[4] - sf[8]));
        if (sf[9] > 0.73824539f) x = sf[4] + (fabsf(sf[4]) * sinf(sf[9] - 0.73824539f) * 0.26175461f);
        if (-sf[9] > 0.73824539f) x = sf[4] - (fabsf(sf[4]) * sinf(-sf[9] - 0.73824539f) * 0.26175461f);
        x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);
        if (hsr) x = c8Fix(x, z.f, z.s1[c], z.s2[c]);
        x = asinf(x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x));
        io[c] = (d * (1.0f - dry_wet)) + (x * dry_wet);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
