#pragma once
/* SMOOTHEQ2 (MESURES §426) — Airwindows' SmoothEQ2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: SmoothEQ2: a four-band EQ whose crossovers (three lowpasses, Bessel-shaped by three stages, then a one-pole
 * pass) move with the four frequency controls; each pass splits, weighs and sums again.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSmoothEQ2 {
  enum { P_HIGH, P_H_MID, P_L_MID, P_BASS, P_HIGH_F, P_H_MID_F, P_L_MID_F, P_BASS_F, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][3][3][2]; float iir[2][3];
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
  static inline void sq2Low(float* q, float f, float res) {
    const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / res + K * K);
    q[0] = K * K * norm; q[1] = 2.0f * q[0]; q[2] = q[0];
    q[3] = 2.0f * (K * K - 1.0f) * norm; q[4] = (1.0f - K / res + K * K) * norm;
  }
  static inline float sq2Run(const float* q, float* s, float x) {
    const float o = (x * q[0]) + s[0];
    s[0] = (x * q[1]) - (o * q[3]) + s[1];
    s[1] = (x * q[2]) - (o * q[4]);
    return o;
  }
  static inline float sq2Gain(float x) { x = (x - 0.5f) * 2.0f; return 1.0f + (x * fabsf(x) * fabsf(x)); }
  static inline float sq2Coef(float hz, float rate) {
    const float K = 2.0f - cosf(6.28318531f * (hz / rate));
    return -sqrtf((K * K) - 1.0f) + K;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high = s->p[P_HIGH]; (void)high;
    const float h_mid = s->p[P_H_MID]; (void)h_mid;
    const float l_mid = s->p[P_L_MID]; (void)l_mid;
    const float bass = s->p[P_BASS]; (void)bass;
    const float high_f = s->p[P_HIGH_F]; (void)high_f;
    const float h_mid_f = s->p[P_H_MID_F]; (void)h_mid_f;
    const float l_mid_f = s->p[P_L_MID_F]; (void)l_mid_f;
    const float bass_f = s->p[P_BASS_F]; (void)bass_f;
    const float g[4] = {sq2Gain(bass), sq2Gain(l_mid), sq2Gain(h_mid), sq2Gain(high)};
    const float tR = high_f - 0.5f, hR = h_mid_f - 0.5f, lR = l_mid_f - 0.5f, bR = bass_f - 0.5f;
    const float hF = 0.75f + ((tR + tR + tR + hR) * 0.125f);
    const float bF = 0.25f + ((lR + bR + bR + bR) * 0.125f);
    const float mF = (hF * 0.5f) + (bF * 0.5f) + ((hR + lR) * 0.125f);
    float Q[3] = {1.0f + (hR - tR), 1.0f + (lR - hR), 1.0f + (bR - lR)};
    for (int k = 0; k < 3; k++) Q[k] = Q[k] > 4.0f ? 4.0f : (Q[k] < 0.125f ? 0.125f : Q[k]);
    const float Fs[3] = {hF, mF, bF};
    static const float RES[3] = {2.24697960f, 0.80193774f, 0.55495813f};
    float q[3][3][5];   // [band high/mid/low][stage A/B/C]
    float coef[3];
    for (int b = 0; b < 3; b++) {
      const float hz = Fs[b] * Fs[b] * Fs[b] * 20000.0f;
      float f = hz / s->rate; f = f > 0.4999f ? 0.4999f : (f < 0.00025f ? 0.00025f : f);
      for (int k = 0; k < 3; k++) sq2Low(q[b][k], f, RES[k] * Q[b]);
      coef[b] = sq2Coef(hz, s->rate);
    }
    for (int c = 0; c < 2; c++) for (int b = 0; b < 3; b++) for (int k = 0; k < 3; k++) for (int j = 0; j < 2; j++)
      if (fabsf(z.st[c][b][k][j]) < 1e-30f) z.st[c][b][k][j] = 0.0f;
    for (int c = 0; c < 2; c++) for (int b = 0; b < 3; b++) if (fabsf(z.iir[c][b]) < 1e-30f) z.iir[c][b] = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        for (int k = 0; k < 3; k++) {
          float tr = v;
          float hm = sq2Run(q[0][k], z.st[c][0][k], tr); tr -= hm;
          float lm = sq2Run(q[1][k], z.st[c][1][k], hm); hm -= lm;
          float bs = sq2Run(q[2][k], z.st[c][2][k], lm); lm -= bs;
          v = (bs * g[0]) + (lm * g[1]) + (hm * g[2]) + (tr * g[3]);
        }
        float* I = z.iir[c];
        float tr = v;
        I[0] = (I[0] * coef[0]) + (tr * (1.0f - coef[0])); float hm = I[0]; tr -= hm;
        I[1] = (I[1] * coef[1]) + (hm * (1.0f - coef[1])); float lm = I[1]; hm -= lm;
        I[2] = (I[2] * coef[2]) + (lm * (1.0f - coef[2])); float bs = I[2]; lm -= bs;
        io[c] = (bs * g[0]) + (lm * g[1]) + (hm * g[2]) + (tr * g[3]);
        if (fabsf(io[c]) < 1e-30f) io[c] = 0.0f;   // a band at zero gain leaves a vanishing residue
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
