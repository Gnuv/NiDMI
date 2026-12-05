#pragma once
/* ZNOTCH (MESURES §426) — Airwindows' ZNotch (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ZNotch: a notch of up to four clamped DF1 stages (« Pôles » blends them in one after another), each driven into its
 * ±1 clamp by a frequency-dependent factor, its input driven and clipped, then a DC blocker, a fixed 15 kHz
 * lowpass with a soft shaper between two of its passes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwZNotch {
  enum { P_INPUT, P_FREQ, P_OUTPUT, P_POLES, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float k[5], ke[5]; float m[4][2][4], me[2][2][4]; float iir[2];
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
  // One DF1 biquad (k: a0 a1 a2 b1 b2; m: x1 x2 y1 y2), its output clamped to ±1 as in the Z filters.
  static inline float zdf1(const float* k, float* m, float x) {
    float o = k[0] * x + k[1] * m[0] + k[2] * m[1] - k[3] * m[2] - k[4] * m[3];
    if (o > 1.0f) o = 1.0f;
    if (o < -1.0f) o = -1.0f;
    m[1] = m[0]; m[0] = x; m[3] = m[2]; m[2] = o; return o;
  }
  static inline float zdf1n(const float* k, float* m, float x) {
    const float o = k[0] * x + k[1] * m[0] + k[2] * m[1] - k[3] * m[2] - k[4] * m[3];
    m[1] = m[0]; m[0] = x; m[3] = m[2]; m[2] = o; return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float poles = s->p[P_POLES]; (void)poles;
    const float f0 = ((freq * freq * freq * 4700.0f) / s->rate) + 0.0009963f;
    const float cf = 1.0f / (0.91f - ((1.0f - freq) * 0.15f));
    {
      const float K = tanf(3.14159265f * f0);
      const float q = 0.618033988749894848f, norm = 1.0f / (1.0f + K / q + K * K);
      z.k[0] = (1.0f + K * K) * norm; z.k[1] = 2.0f * (K * K - 1.0f) * norm; z.k[2] = z.k[0]; z.k[3] = z.k[1]; z.k[4] = (1.0f - K / q + K * K) * norm;
      float fe = 15160.0f / s->rate; if (fe > 0.49f) fe = 0.49f;
      const float Ke = tanf(3.14159265f * fe), ne = 1.0f / (1.0f + Ke / 0.7071f + Ke * Ke);
      z.ke[0] = Ke * Ke * ne; z.ke[1] = 2.0f * z.ke[0]; z.ke[2] = z.ke[0]; z.ke[3] = 2.0f * (Ke * Ke - 1.0f) * ne;
      z.ke[4] = (1.0f - Ke / 0.7071f + Ke * Ke) * ne;
    }
    float inTrim = input * 10.0f; inTrim *= inTrim; inTrim *= inTrim;
    const float outPad = output * 10.0f;
    const float iirAmt = 0.00069f / overallscale;
    const float trim = 0.1f + (3.712f * f0);
    float w[4] = {1.0f, 1.0f, 1.0f, poles * poles * 4.0f};
    if (w[3] < 1.0f) { w[0] = w[3]; w[1] = w[2] = w[3] = 0.0f; }
    else if (w[3] < 2.0f) { w[1] = w[3] - 1.0f; w[2] = w[3] = 0.0f; }
    else if (w[3] < 3.0f) { w[2] = w[3] - 2.0f; w[3] = 0.0f; }
    else w[3] -= 3.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float overallDry = io[c];
        float v = io[c] * inTrim;
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        v *= trim;
        v *= cf;
        v = zdf1(z.k, z.m[0][c], v);
        for (int i = 1; i < 4; i++) if (w[i] > 0.0f) v = (zdf1(z.k, z.m[i][c], v * cf) * w[i]) + (v * (1.0f - w[i]));
        v *= cf;
        z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt); v -= z.iir[c];
        v = zdf1n(z.ke, z.me[0][c], v);
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        v -= v * v * v * v * v * 0.1768f;
        v = zdf1n(z.ke, z.me[1][c], v);
        v *= outPad;
        io[c] = w[0] != 1.0f ? (v * w[0]) + (overallDry * (1.0f - w[0])) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
