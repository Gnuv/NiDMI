#pragma once
/* BEZEQ3 (MESURES §426) — Airwindows' BezEQ3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BezEQ3: a four-band EQ of undersampled Bezier curves (three splits, run three times over), each band at
 * its level, each split movable.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBezEQ3 {
  enum { P_HIGH, P_HMID, P_LMID, P_BASS, P_HIGH_F, P_HMID_F, P_LMID_F, P_BASS_F, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hm[3][9], md[3][9], lm[3][9];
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
  // BezEQ3/4: one band split by an undersampled Bezier curve (four points), run three times in series.
  // k: A, B, C, D (each L, R), then the cycle.
  static inline void bezStep(float* k, const float in[2], float derez, float hit, float* out, float trimX, bool x4) {
    float *A = k, *B = k + 2, *C = k + 4, *D = k + 6, &cyc = k[8];
    cyc += derez;
    for (int c = 0; c < 2; c++) A[c] += in[c] * derez;
    if (cyc > hit) {
      for (int c = 0; c < 2; c++) { D[c] = C[c]; C[c] = B[c]; B[c] = A[c] * (0.5f - (derez * 0.082f)); A[c] = 0.0f; }
      cyc = 0.0f;
    }
    const float X = x4 ? cyc : cyc * trimX;
    for (int c = 0; c < 2; c++) out[c] = C[c] + (D[c] * (1.0f - X) * (1.0f - X)) + (C[c] * 2.0f * (1.0f - X) * X) + (B[c] * X * X);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high = s->p[P_HIGH]; (void)high;
    const float hmid = s->p[P_HMID]; (void)hmid;
    const float lmid = s->p[P_LMID]; (void)lmid;
    const float bass = s->p[P_BASS]; (void)bass;
    const float high_f = s->p[P_HIGH_F]; (void)high_f;
    const float hmid_f = s->p[P_HMID_F]; (void)hmid_f;
    const float lmid_f = s->p[P_LMID_F]; (void)lmid_f;
    const float bass_f = s->p[P_BASS_F]; (void)bass_f;
    const float hiG = (powf(high + 0.5f, 3.0f) + 3.0f) * 0.25f, hmG = (powf(hmid + 0.5f, 3.0f) + 3.0f) * 0.25f;
    const float lmG = (powf(lmid + 0.5f, 3.0f) + 3.0f) * 0.25f, baG = (powf(bass + 0.5f, 3.0f) + 3.0f) * 0.25f;
    const float tR = (1.0f - (1.0f - high_f) * (1.0f - high_f)) - 0.5f, hR = hmid_f - 0.5f, lR = lmid_f - 0.5f, bR = bass_f * bass_f - 0.5f;
    float HM = powf(0.75f + ((tR + tR + tR + hR) * 0.125f), 1.618f) / overallscale;
    float LM = powf(0.25f + ((lR + bR + bR + bR) * 0.125f), 1.618f) / overallscale;
    float M = powf((HM * 0.5f) + (LM * 0.5f) + ((hR + lR) * 0.125f), 1.618f) / overallscale;
    const float qH = 1.0f, qM = 1.0f, qL = 1.0f; const float num = 1.0f; const bool x4 = false;
    float tr[3]; float* dz[3] = {&HM, &M, &LM};
    for (int k = 0; k < 3; k++) {
      int st = 999999; if (*dz[k] > 0.000001f) st = (int)(1.0f / *dz[k]);
      *dz[k] = num / st;
      tr[k] = 1.0f - (*dz[k] * ((float)st / (st + 1.0f)));
    }
    const float hitH = x4 ? tr[0] : 1.0f, hitM = x4 ? tr[1] : 1.0f, hitL = x4 ? tr[2] : 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int p = 0; p < 3; p++) {
        float hi[2] = {io[0], io[1]}, hm2[2], lm2[2], ba[2];
        bezStep(z.hm[p], hi, HM, hitH, hm2, tr[0], x4);
        for (int c = 0; c < 2; c++) { hm2[c] *= qH; hi[c] -= hm2[c]; }
        bezStep(z.md[p], hm2, M, hitM, lm2, tr[1], x4);
        for (int c = 0; c < 2; c++) { lm2[c] *= qM; hm2[c] -= lm2[c]; }
        bezStep(z.lm[p], lm2, LM, hitL, ba, tr[2], x4);
        for (int c = 0; c < 2; c++) { ba[c] *= qL; lm2[c] -= ba[c]; io[c] = (hi[c] * hiG) + (hm2[c] * hmG) + (lm2[c] * lmG) + (ba[c] * baG); }
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
