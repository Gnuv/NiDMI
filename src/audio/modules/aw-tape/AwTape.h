#pragma once
/* TAPE (MESURES §426) — Airwindows' Tape (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Tape: a tape stage — the signal through a sine, a wide resonant band and an arcsine, two interleaved head
 * bumps, highs softened, a soft saturation boosted by Slam outside the unboxed part, then a soft clip.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTape {
  enum { P_SLAM, P_BUMP, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float roll[2][2]; float bump[2][2]; float bq[2][4][2]; float last[2]; bool flip;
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
  struct TpBq { float b0, b2, a1, a2; };
  static inline void tpBand(TpBq& q, float f, float res) {
    const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / res + K * K);
    q.b0 = K / res * norm; q.b2 = -q.b0;
    q.a1 = 2.0f * (K * K - 1.0f) * norm; q.a2 = (1.0f - K / res + K * K) * norm;
  }
  static inline float tpRun(const TpBq& q, float* s, float v) {   // transposed direct form 2
    const float o = (v * q.b0) + s[0];
    s[0] = -(o * q.a1) + s[1];
    s[1] = (v * q.b2) - (o * q.a2);
    return o;
  }
  static inline float tpArc(float v) { if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; return asinf(v); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float slam = s->p[P_SLAM]; (void)slam;
    const float bump = s->p[P_BUMP]; (void)bump;
    const float inputgain = powf(10.0f, ((slam - 0.5f) * 24.0f) / 20.0f);
    const float bumpgain = bump * 0.1f;
    const float headBumpFreq = 0.12f / overallscale;
    const float softness = 0.618033988749894848f;
    const float rollAmount = (1.0f - softness) / overallscale;
    TpBq qBump, qBody;
    tpBand(qBump, 0.0072f / overallscale, 0.0009f);
    tpBand(qBody, 0.032f / overallscale, 0.0007f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      const int f = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float dry = v;
        z.roll[c][f] = (z.roll[c][f] * (1.0f - rollAmount)) + (v * rollAmount);
        const float highs = v - z.roll[c][f];
        float hb = z.bump[c][f] + (v * 0.05f);
        hb -= hb * hb * hb * headBumpFreq;
        hb = sinf(hb);
        z.bump[c][f] = tpArc(tpRun(qBump, z.bq[c][f], hb));
        v = tpArc(tpRun(qBody, z.bq[c][2 + f], sinf(v)));
        const float ground = dry - v;
        if (inputgain != 1.0f) v *= inputgain;
        float soften = fabsf(highs) * 1.57079633f;
        if (soften > 1.57079633f) soften = 1.57079633f;
        soften = 1.0f - cosf(soften);
        if (highs > 0.0f) v -= soften;
        if (highs < 0.0f) v += soften;
        if (v > 1.2533141373155f) v = 1.2533141373155f;
        if (v < -1.2533141373155f) v = -1.2533141373155f;
        v = fabsf(v) == 0.0f ? 0.0f : sinf(v * fabsf(v)) / fabsf(v);
        const float suppress = (1.0f - fabsf(v)) * 0.00013f;
        for (int k = 0; k < 2; k++) {
          if (z.bump[c][k] > suppress) z.bump[c][k] -= suppress;
          if (z.bump[c][k] < -suppress) z.bump[c][k] += suppress;
        }
        v += ground;
        v += (z.bump[c][0] + z.bump[c][1]) * bumpgain;
        float& ls = z.last[c];
        if (ls >= 0.99f) ls = v < 0.99f ? (0.99f * softness) + (v * (1.0f - softness)) : 0.99f;
        if (ls <= -0.99f) ls = v > -0.99f ? (-0.99f * softness) + (v * (1.0f - softness)) : -0.99f;
        if (v > 0.99f) v = ls < 0.99f ? (0.99f * softness) + (ls * (1.0f - softness)) : 0.99f;
        if (v < -0.99f) v = ls > -0.99f ? (-0.99f * softness) + (ls * (1.0f - softness)) : -0.99f;
        ls = v;
        if (v > 0.99f) v = 0.99f; if (v < -0.99f) v = -0.99f;
        io[c] = v;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
