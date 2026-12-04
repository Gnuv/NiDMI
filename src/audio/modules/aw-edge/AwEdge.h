#pragma once
/* EDGE (MESURES §424) — Airwindows' Edge (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: seven Butterworth lowpass stages with a gain and a hard clip between each: an edge of
 * distortion that stays smooth, its highs rolled off where you set them.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwEdge {
  enum { P_GAIN, P_LOWPASS, P_HIGHPASS, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2], st[2][7][2], lps; bool primed;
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
  static inline float biq(float x, const float* c, float* s) {   // transposed direct form 2: c = a0 a1 a2 b1 b2
    const float o = x * c[0] + s[0];
    s[0] = x * c[1] - o * c[3] + s[1];
    s[1] = x * c[2] - o * c[4];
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
    static constexpr float kQ[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    if (!z.primed) { z.lps = lowpass; z.primed = true; }
    z.lps += (lowpass - z.lps) * 0.125f;
    float cutoff = z.lps * 25000.0f / (float)s->rate;
    if (cutoff > 0.49f) cutoff = 0.49f; if (cutoff < 0.001f) cutoff = 0.001f;
    float iirAmount = highpass * highpass * highpass * 0.5f; if (iirAmount < 0.00000001f) iirAmount = 0.00000001f;
    iirAmount /= overallscale;
    const float K = tanf(3.14159265f * cutoff);
    float cc[7][5];
    for (int k = 0; k < 7; k++) {
      const float norm = 1.0f / (1.0f + K / kQ[k] + K * K);
      cc[k][0] = K * K * norm; cc[k][1] = 2.0f * cc[k][0]; cc[k][2] = cc[k][0];
      cc[k][3] = 2.0f * (K * K - 1.0f) * norm; cc[k][4] = (1.0f - K / kQ[k] + K * K) * norm;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        z.iir[c] = z.iir[c] * (1.0f - iirAmount) + x[c] * iirAmount;
        float v = x[c] - z.iir[c];
        for (int k = 0; k < 7; k++) {
          v = biq(v, cc[k], z.st[c][k]);
          if (k < 6) { v *= gain; v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v); }
        }
        x[c] = v * dry_wet * output + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
