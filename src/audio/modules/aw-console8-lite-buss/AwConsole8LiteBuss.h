#pragma once
/* CONSOLE8LITEBUSS (MESURES §426) — Airwindows' Console8LiteBuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Console8LiteBuss: Console8's buss, light — a level-following DC blocker, a slew limiter on the second
 * difference, the Console8 decode (arcsine), the fader (ramped through each block) with a sine, the fader again and
 * ClipOnly2; above 49 kHz two fixed lowpasses at 24 kHz, as upstream.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole8LiteBuss {
  enum { P_FADER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float fx[5], fxb[5]; float mf[2][4], mfb[2][4]; float iA[2], iB[2], soft[2][10]; float trA, trB; float last[2], inter[2][17]; bool wp[2], wn[2]; bool init;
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
  static inline float fmx(float a, float b) { return a > b ? a : b; }
  static inline float fmn(float a, float b) { return a < b ? a : b; }
  // ClipOnly2, one channel: a clipper that only acts on the samples that clip, with the latency of one 44.1 kHz sample.
  static inline float clipOnly2(float v, float& last, float* inter, bool& pos, bool& neg, int spacing) {
    if (v > 4.0f) v = 4.0f; if (v < -4.0f) v = -4.0f;
    if (pos) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
    pos = false;
    if (v > 0.9549925859f) { pos = true; v = 0.7058208f + (last * 0.2609148f); }
    if (neg) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
    neg = false;
    if (v < -0.9549925859f) { neg = true; v = -0.7058208f + (last * 0.2609148f); }
    inter[spacing] = v;
    v = last;
    for (int x = spacing; x > 0; x--) inter[x - 1] = inter[x];
    last = inter[0];
    return v;
  }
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
    const float fader = s->p[P_FADER]; (void)fader;
    const float iirAmountA = 12.66f / s->rate;
    const bool hsr = s->rate > 49000.0f;
    if (hsr) {
      float f = 24000.0f / s->rate; if (f > 0.49f) f = 0.49f;
      const float K = tanf(3.14159265f * f);
      const float q[2] = {0.55495813f, 0.5f};
      float* kk[2] = {z.fx, z.fxb};
      for (int i = 0; i < 2; i++) {
        const float norm = 1.0f / (1.0f + K / q[i] + K * K);
        kk[i][0] = K * K * norm; kk[i][1] = 2.0f * kk[i][0]; kk[i][2] = kk[i][0];
        kk[i][3] = 2.0f * (K * K - 1.0f) * norm; kk[i][4] = (1.0f - K / q[i] + K * K) * norm;
      }
    }
    if (!z.init) { z.trA = z.trB = 0.5f; z.init = true; }
    z.trA = z.trB; z.trB = fader * 2.0f;
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd == 3) cycleEnd = 4; if (cycleEnd > 4) cycleEnd = 4;
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    int left = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      left--;
      const float position = (float)left / (float)frames;
      const float inTrim = (z.trA * position) + (z.trB * (1.0f - position));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        z.iA[c] = (z.iA[c] * (1.0f - iirAmountA)) + (v * iirAmountA);
        const float ab = fabsf(z.iA[c]) + 0.00001f;
        z.iB[c] = (z.iB[c] * (1.0f - ab)) + (z.iA[c] * ab);
        v -= z.iB[c];
        float* sf = z.soft[c];
        if (cycleEnd == 4) { for (int i = 8; i > 0; i--) sf[i] = sf[i - 1]; }
        else if (cycleEnd == 2) { sf[8] = sf[6]; sf[6] = sf[4]; sf[4] = sf[2]; sf[2] = sf[0]; }
        else { sf[8] = sf[4]; sf[4] = sf[0]; }
        sf[0] = v;
        sf[9] = (sf[0] - sf[4]) - (sf[4] - sf[8]);
        if (sf[9] > 0.56852180f) v = sf[4] + (fabsf(sf[4]) * sinf(sf[9] - 0.56852180f) * 0.4314782f);
        if (-sf[9] > 0.56852180f) v = sf[4] - (fabsf(sf[4]) * sinf(-sf[9] - 0.56852180f) * 0.4314782f);
        if (v > 1.57079633f) v = 1.57079633f;
        if (v < -1.57079633f) v = -1.57079633f;
        if (hsr) v = zdf1n(z.fx, z.mf[c], v);
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        v = asinf(v);
        v *= inTrim; if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f; v = sinf(v);
        if (hsr) v = zdf1n(z.fxb, z.mfb[c], v);
        v *= inTrim;
        io[c] = clipOnly2(v, z.last[c], z.inter[c], z.wp[c], z.wn[c], spacing);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
