#pragma once
/* INFINITY2 (MESURES §426) — Airwindows' Infinity2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Infinity2: Infinity with its feedback set (Feedback), every line damped, and the allpasses mixed with the dry
 * input (Allpass) — four halving allpasses into eight delay lines in two Householder groups.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwInfinity2 {
  enum { P_FILTER, P_SIZE, P_DAMPING, P_ALLPASS, P_FEEDBACK, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float a[2][68732]; float fb[2][8]; float sA[2][2], sB[2][2], sC[2][2]; int cnt[12];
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
  static inline float infAp(float* a, int& c, int d, float v) {   // a halving allpass on a delay line
    int t = c + 1; if (t < 0 || t > d) t = 0;
    v -= a[t] * 0.5f;
    a[c] = v;
    v *= 0.5f;
    c++; if (c < 0 || c > d) c = 0;
    return v + a[c];
  }
  static inline float infTap(const float* a, int c, int d) { return a[c - ((c > d) ? d + 1 : 0)]; }
  static inline float infRun(const float* q, float* s, float v) {   // transposed direct form 2, q = b0 b1 b2 a1 a2
    const float o = (v * q[0]) + s[0];
    s[0] = (v * q[1]) - (o * q[3]) + s[1];
    s[1] = (v * q[2]) - (o * q[4]);
    return o;
  }
  static inline void infLow(float* q, float f, float res) {
    const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / res + K * K);
    q[0] = K * K * norm; q[1] = 2.0f * q[0]; q[2] = q[0];
    q[3] = 2.0f * (K * K - 1.0f) * norm; q[4] = (1.0f - K / res + K * K) * norm;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float filter = s->p[P_FILTER]; (void)filter;
    const float size = s->p[P_SIZE]; (void)size;
    const float damping = s->p[P_DAMPING]; (void)damping;
    const float allpass = s->p[P_ALLPASS]; (void)allpass;
    const float feedback = s->p[P_FEEDBACK]; (void)feedback;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static const int OF[12] = {0,8111,15622,22933,29844,36155,42266,47777,52688,57199,61510,65421};
    static const int PR[12] = {79, 73, 71, 67, 61, 59, 53, 47, 43, 41, 37, 31};
    float f = ((filter * filter * 9900.0f) + 100.0f) / s->rate; if (f > 0.49f) f = 0.49f;
    float qA[5], qB[5], qC[5];
    infLow(qA, f, 0.618033988749894848f);
    infLow(qB, f, (filter * 0.5f) + 0.118033988749894848f);
    infLow(qC, f, 0.5f);
    const float damp = damping * damping * 0.5f;
    const float sz = (size * size * 99.0f) + 1.0f;
    const float fbk = 1.0f - powf(1.0f - feedback, 4.0f);
    int dl[12]; for (int k = 0; k < 12; k++) dl[k] = (int)(PR[k] * sz);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      int cn[12];
      float o[2];
      for (int c = 0; c < 2; c++) {
        for (int k = 0; k < 12; k++) cn[k] = z.cnt[k];
        float* A = z.a[c];
        const float dry = io[c];
        float v = infRun(qA, z.sA[c], dry);
        float ap[4];
        for (int k = 0; k < 4; k++) ap[k] = infAp(A + OF[8 + k], cn[8 + k], dl[8 + k], v);
        if (allpass != 1.0f) for (int k = 0; k < 4; k++) ap[k] = (ap[k] * allpass) + (dry * (1.0f - allpass));
        static const int SRC[8] = {0, 1, 2, 3, 0, 1, 2, 3};
        for (int k = 0; k < 8; k++) { A[OF[k] + cn[k]] = ap[SRC[k]] + (z.fb[c][k] * fbk); cn[k]++; if (cn[k] < 0 || cn[k] > dl[k]) cn[k] = 0; }
        float in8[8];
        for (int k = 0; k < 8; k++) in8[k] = infTap(A + OF[k], cn[k], dl[k]);
        for (int k = 0; k < 8; k++) {
          int n = cn[k] + 1; n -= (n > dl[k]) ? dl[k] + 1 : 0;
          in8[k] = (in8[k] * (1.0f - damp)) + (A[OF[k] + n] * damp);
        }
        float dbA = 0.5f, dbE = 0.5f, dbDry = 0.5f;
        if (fabsf(in8[0]) > 0.4f) dbA -= (fabsf(in8[0]) - 0.4f) * 0.2f;
        if (fabsf(in8[4]) > 0.4f) dbE -= (fabsf(in8[4]) - 0.4f) * 0.2f;
        if (fabsf(dry) > 0.4f) dbDry -= (fabsf(dry) - 0.4f) * 0.2f;
        if (dbA < 0.0f) dbA = 0.0f; if (dbE < 0.0f) dbE = 0.0f; if (dbDry < 0.0f) dbDry = 0.0f;   // upstream turns negative past 2.9
        for (int g = 0; g < 8; g += 4) {
          const float sum = in8[g] + in8[g + 1] + in8[g + 2] + in8[g + 3];
          for (int j = 0; j < 4; j++) z.fb[c][g + j] = (in8[g + j] * 2.0f - sum) * (j == 0 ? (g == 0 ? dbA : dbE) : dbDry);
        }
        v = (in8[0] + in8[1] + in8[2] + in8[3] + in8[4] + in8[5] + in8[6] + in8[7]) / 8.0f;
        v = infRun(qB, z.sB[c], v);
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        v = asinf(v);
        v = infRun(qC, z.sC[c], v);
        o[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
      }
      for (int k = 0; k < 12; k++) z.cnt[k] = cn[k];
      l = o[0]; r = o[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
