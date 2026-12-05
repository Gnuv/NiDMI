#pragma once
/* FATEQ (MESURES §426) — Airwindows' FatEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: FatEQ: three pear filters split the signal into four bands, six times over, each band saturated (above
 * centre) or softened (below) by its own level, then ClipOnly2.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFatEQ {
  enum { P_HIGH, P_H_MID, P_L_MID, P_BASS, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pr[3][2][6][2]; float last[2]; float inter[2][16]; bool wasPos[2], wasNeg[2];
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
  static inline float feqPear(float* p, float x, float f) {
    const float slew = ((x - p[0]) + p[1]) * f * 0.5f;
    p[0] = (f * x) + ((1.0f - f) * (p[0] + p[1]));
    p[1] = slew;
    return p[0];
  }
  static inline float feqSat(float x, float lev) {
    float alt = x;
    if (lev > 1.0f) {
      alt = x * 1.57079633f; alt = alt > 1.57079633f ? 1.57079633f : (alt < -1.57079633f ? -1.57079633f : alt);
      const float X = alt * alt; float t = alt * X;
      alt -= t / 6.0f; t *= X; alt += t / 120.0f; t *= X; alt -= t / 5040.0f; t *= X; alt += t / 362880.0f; t *= X; alt -= t / 39916800.0f;
    }
    if (lev < 1.0f) {
      alt = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
      const float pol = alt; const float X = x * alt; float t = X;
      alt = t / 2.0f; t *= X; alt -= t / 24.0f; t *= X; alt += t / 720.0f; t *= X; alt -= t / 40320.0f; t *= X; alt += t / 3628800.0f;
      if (pol < 0.0f) alt = -alt;
    }
    const float d = fabsf(lev - 1.0f);
    return (x * (1.0f - d)) + (alt * d);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high = s->p[P_HIGH]; (void)high;
    const float h_mid = s->p[P_H_MID]; (void)h_mid;
    const float l_mid = s->p[P_L_MID]; (void)l_mid;
    const float bass = s->p[P_BASS]; (void)bass;
    const float output = s->p[P_OUTPUT]; (void)output;
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 15) spacing = 15;
    float top = high * 2.0f; if (top < 1.0f) top = sqrtf(top);
    float lv[3] = {h_mid * 2.0f, l_mid * 2.0f, bass * 2.0f};
    for (int k = 0; k < 3; k++) if (lv[k] < 1.0f) lv[k] = sqrtf(lv[k]);
    const float ff = sqrtf(overallscale) + (overallscale * 0.5f);
    const float fq[3] = {powf(0.564f, ff + 0.85f), powf(0.564f, ff + 4.1f), powf(0.564f, ff + 7.1f)};
    for (int k = 0; k < 3; k++) for (int c = 0; c < 2; c++) for (int x = 0; x < 6; x++) for (int j = 0; j < 2; j++)
      if (fabsf(z.pr[k][c][x][j]) < 1e-30f) z.pr[k][c][x][j] = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int x = 0; x < 6; x++) {
        float bA[2], bB[2], bC[2];
        for (int c = 0; c < 2; c++) {
          bA[c] = feqPear(z.pr[0][c][x], io[c], fq[0]);
          io[c] -= bA[c];
          bB[c] = feqPear(z.pr[1][c][x], bA[c], fq[1]);
          bA[c] -= bB[c];
          bC[c] = feqPear(z.pr[2][c][x], bB[c], fq[2]);
          bB[c] -= bC[c];
        }
        for (int c = 0; c < 2; c++) {
          io[c] = feqSat(io[c], top);
          io[c] += feqSat(bA[c], lv[0]);
          io[c] += feqSat(bB[c], lv[1]);
          io[c] += feqSat(bC[c], lv[2]);
        }
      }
      for (int c = 0; c < 2; c++) {
        float v = io[c] * output;
        v = v > 4.0f ? 4.0f : (v < -4.0f ? -4.0f : v);
        float& last = z.last[c];
        if (z.wasPos[c]) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
        z.wasPos[c] = false;
        if (v > 0.9549925859f) { z.wasPos[c] = true; v = 0.7058208f + (last * 0.2609148f); }
        if (z.wasNeg[c]) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
        z.wasNeg[c] = false;
        if (v < -0.9549925859f) { z.wasNeg[c] = true; v = -0.7058208f + (last * 0.2609148f); }
        float* I = z.inter[c];
        I[spacing] = v;
        v = last;
        for (int k = spacing; k > 0; k--) I[k - 1] = I[k];
        last = I[0];
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
