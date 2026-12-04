#pragma once
/* TAPEHACK2 (MESURES §420) — Airwindows' TapeHack2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a tape saturation that darkens where the sound moves fast — averages of 2 to 32 samples
 * (more at high rates) blended in by the slew, before and after the saturation.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTapeHack2 {
  enum { P_INPUT, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float avg[2][5][32], post[2][5][32]; float lastDark[2]; int avgPos;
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
  static inline float tapeSat(float x) {   // Airwindows' TapeHack: a Taylor series of sin, clamped where it turns back
    if (x > 2.305929007734908f) x = 2.305929007734908f; if (x < -2.305929007734908f) x = -2.305929007734908f;
    const float a2 = x * x;
    float e = x * a2; x -= e / 6.0f;
    e *= a2; x += e / 69.0f;
    e *= a2; x -= e / 2530.08f;
    e *= a2; x += e / 224985.6f;
    e *= a2; x -= e / 9979200.0f;
    return x;
  }
  static inline float dark(float v, float (*a)[32], int spacing, int pos) {
    static const int SIZES[5] = {32, 16, 8, 4, 2};
    for (int b = 0; b < 5; b++) {
      const int n = SIZES[b];
      if (spacing > n - 1) {
        a[b][pos % n] = v;
        v = 0.0f;
        for (int k = 0; k < n; k++) v += a[b][k];
        v /= (float)n;
      }
    }
    return v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int spacing = (int)floorf(overallscale * 2.0f); if (spacing < 2) spacing = 2; if (spacing > 32) spacing = 32;
    const float inputGain = input * 10.0f;
    const float outputGain = output * 0.9239f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.avgPos > 31) z.avgPos = 0;
      float x[2] = {l, r};
      for (int k = 0; k < 2; k++) {
        const float dry = x[k];
        float v = x[k] * inputGain;
        const float d = dark(v, z.avg[k], spacing, z.avgPos);
        float slew = fabsf(z.lastDark[k] - v) * 0.12f * overallscale; if (slew > 1.0f) slew = 1.0f;
        slew = 1.0f - (1.0f - slew * 1.0f - slew);      // as written upstream: twice the slew
        v = v * (1.0f - slew) + d * slew;
        z.lastDark[k] = d;
        v = tapeSat(v);
        const float d2 = dark(v, z.post[k], spacing, z.avgPos);
        v = v * (1.0f - slew) + d2 * slew;
        x[k] = v * outputGain * dry_wet + dry * (1.0f - dry_wet);
      }
      z.avgPos++;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
