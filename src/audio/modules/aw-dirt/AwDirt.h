#pragma once
/* DIRT (MESURES §426) — Airwindows' Dirt (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Dirt: a gentle highpass, then seven Butterworth-tuned lowpass stages with a soft square-law clip between each,
 * the gain (Gain) pushing every stage a little harder.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDirt {
  enum { P_GAIN, P_LOWPASS, P_HIGHPASS, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[7][2][4]; float iir[2]; float cut;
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
  struct Lp2 { float a0, a1, a2, b1, b2; };
  static inline Lp2 lp2Make(float f, float q) {
    Lp2 c; const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / q + K * K);
    c.a0 = K * K * norm; c.a1 = 2.0f * c.a0; c.a2 = c.a0;
    c.b1 = 2.0f * (K * K - 1.0f) * norm; c.b2 = (1.0f - K / q + K * K) * norm;
    return c;
  }
  static inline float tdf2(const Lp2& c, float* s, float x) {
    const float o = (c.a0 * x) + (c.a1 * s[0]) + (c.a2 * s[1]) - (c.b1 * s[2]) - (c.b2 * s[3]);
    s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = o;
    return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float gain = s->p[P_GAIN]; (void)gain;
    const float lowpass = s->p[P_LOWPASS]; (void)lowpass;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float ig = 1.0f - gain;
    const float inTrim = (1.0f - (ig * ig)) + 1.0f;
    float cutoff = (lowpass * 25000.0f) / s->rate;
    if (cutoff > 0.49f) cutoff = 0.49f; if (cutoff < 0.001f) cutoff = 0.001f;
    float iirAmount = highpass * highpass * highpass * 0.5f;
    if (iirAmount < 0.00000001f) iirAmount = 0.00000001f;
    iirAmount /= overallscale;
    if (z.cut <= 0.0f) z.cut = cutoff;
    z.cut *= powf(cutoff / z.cut, 0.1f);
    cutoff = z.cut;
    static const float RESO[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    Lp2 f[7];
    for (int i = 0; i < 7; i++) f[i] = lp2Make(cutoff, RESO[i]);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        z.iir[c] = (z.iir[c] * (1.0f - iirAmount)) + (dry * iirAmount);
        float v = dry - z.iir[c];
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        for (int i = 0; i < 7; i++) {
          v = tdf2(f[i], z.st[i][c], v);
          if (i < 6) { if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; v = (v - (v * fabsf(v) * 0.5f)) * inTrim; }
        }
        io[c] = (v * dry_wet * output) + (dry * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
