#pragma once
/* ZREGION2 (MESURES §426) — Airwindows' ZRegion2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ZRegion2: ZRegion in transposed biquads, its filters, input trim, Poles and Dry/Wet gliding across each block
 * from their last values — five sine-clipped bandpasses swept from First to Last, then the opamp stage.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwZRegion2 {
  enum { P_INPUT, P_FIRST, P_LAST, P_POLES, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float qa[5][4]; float tA, pA, wA; float bq[2][5][2]; float iir[2]; float e[2][2], f[2][2]; bool init;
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
  struct RgBq { float b0, b2, a1, a2; };
  static inline void rgBand(RgBq& q, float f) {   // the upstream bandpass, Q 0.7071
    const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / 0.7071f + K * K);
    q.b0 = K / 0.7071f * norm; q.b2 = -q.b0;
    q.a1 = 2.0f * (K * K - 1.0f) * norm; q.a2 = (1.0f - K / 0.7071f + K * K) * norm;
  }
  static inline float rgStage(const RgBq& q, float* s, float v, float clip, float comp) {
    // gain into a sine clip, then the bandpass (direct form 1), back to level
    v *= clip;
    if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f;
    v = sinf(v);
    const float o = q.b0 * v + q.b2 * s[1] - q.a1 * s[2] - q.a2 * s[3];
    s[1] = s[0]; s[0] = v; s[3] = s[2]; s[2] = o;
    return o / comp;
  }

  static inline float rgStageT(const RgBq& q, float* s, float v, float clip, float comp) {
    // the same stage in transposed direct form 2, as ZRegion2
    v *= clip;
    if (v > 1.57079633f) v = 1.57079633f; if (v < -1.57079633f) v = -1.57079633f;
    v = sinf(v);
    const float o = v * q.b0 + s[0];
    s[0] = -(o * q.a1) + s[1];
    s[1] = (v * q.b2) - (o * q.a2);
    return o / comp;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float first = s->p[P_FIRST]; (void)first;
    const float last = s->p[P_LAST]; (void)last;
    const float poles = s->p[P_POLES]; (void)poles;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float mid = (first + last) * 0.5f;
    const float spread = 1.001f - fabsf(first - last);
    const float fq[5] = {first, (first + mid) * 0.5f, mid, (mid + last) * 0.5f, last};
    RgBq qb[5]; float comp[5], clip[5];
    for (int k = 0; k < 5; k++) {
      float f = (fq[k] * fq[k] * fq[k] * 20000.0f) / s->rate;
      if (f < 0.00009f) f = 0.00009f;
      if (f > 0.49f) f = 0.49f;
      comp[k] = sqrtf(f) * 6.4f * spread;
      clip[k] = 0.75f + (f * poles * 37.0f);
      rgBand(qb[k], f);
    }
    float tB = input * 10.0f; tB *= tB; tB *= tB;
    if (!z.init) { for (int k = 0; k < 5; k++) { z.qa[k][0] = qb[k].b0; z.qa[k][1] = qb[k].b2; z.qa[k][2] = qb[k].a1; z.qa[k][3] = qb[k].a2; } z.tA = tB; z.pA = poles; z.wA = dry_wet; z.init = true; }
    RgBq qa[5]; for (int k = 0; k < 5; k++) { qa[k].b0 = z.qa[k][0]; qa[k].b2 = z.qa[k][1]; qa[k].a1 = z.qa[k][2]; qa[k].a2 = z.qa[k][3]; }
    const float tA = z.tA, pA = z.pA, wA = z.wA;
    for (int k = 0; k < 5; k++) { z.qa[k][0] = qb[k].b0; z.qa[k][1] = qb[k].b2; z.qa[k][2] = qb[k].a1; z.qa[k][3] = qb[k].a2; }
    z.tA = tB; z.pA = poles; z.wA = dry_wet;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 5; k++) for (int j = 0; j < 2; j++)
      if (fabsf(z.bq[c][k][j]) < 1e-30f) z.bq[c][k][j] = 0.0f;
    for (int c = 0; c < 2; c++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.e[c][j]) < 1e-30f) z.e[c][j] = 0.0f; if (fabsf(z.f[c][j]) < 1e-30f) z.f[c][j] = 0.0f;
    }
    const float iirAmt = 0.00069f / overallscale;
    float fe = 15500.0f / s->rate; if (fe > 0.49f) fe = 0.49f;
    const float K = tanf(3.14159265f * fe);
    const float norm = 1.0f / (1.0f + K / 0.935f + K * K);
    const float e0 = K * K * norm, e1 = 2.0f * e0, e3 = 2.0f * (K * K - 1.0f) * norm, e4 = (1.0f - K / 0.935f + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float tm = (float)(frames - 1 - i) / (float)frames;
      RgBq q[5];
      for (int k = 0; k < 5; k++) {
        q[k].b0 = (qa[k].b0 * tm) + (qb[k].b0 * (1.0f - tm)); q[k].b2 = (qa[k].b2 * tm) + (qb[k].b2 * (1.0f - tm));
        q[k].a1 = (qa[k].a1 * tm) + (qb[k].a1 * (1.0f - tm)); q[k].a2 = (qa[k].a2 * tm) + (qb[k].a2 * (1.0f - tm));
      }
      const float trim = (tA * tm) + (tB * (1.0f - tm));
      float sw[5] = {1.0f, 1.0f, 1.0f, 1.0f, ((pA * tm) + (poles * (1.0f - tm))) * 4.0f};
      if (sw[4] < 1.0f) { sw[1] = sw[4]; sw[2] = sw[3] = sw[4] = 0.0f; }
      else if (sw[4] < 2.0f) { sw[2] = sw[4] - 1.0f; sw[3] = sw[4] = 0.0f; }
      else if (sw[4] < 3.0f) { sw[3] = sw[4] - 2.0f; sw[4] = 0.0f; }
      else sw[4] -= 3.0f;
      const float wet = (wA * tm) + (dry_wet * (1.0f - tm));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = dry * trim;
        v = rgStageT(q[0], z.bq[c][0], v, clip[0], comp[0]);
        for (int k = 1; k < 5; k++)
          if (sw[k] > 0.0f) v = (rgStageT(q[k], z.bq[c][k], v, clip[k], comp[k]) * sw[k]) + (v * (1.0f - sw[k]));
        if (fabsf(z.iir[c]) < 1.18e-37f) z.iir[c] = 0.0f;
        z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt);
        v -= z.iir[c];
        float* E = z.e[c];
        float o = (v * e0) + E[0];
        E[0] = (v * e1) - (o * e3) + E[1];
        E[1] = (v * e0) - (o * e4); v = o;
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        v -= v * v * v * v * v * 0.1768f;
        float* F = z.f[c];
        o = (v * e0) + F[0];
        F[0] = (v * e1) - (o * e3) + F[1];
        F[1] = (v * e0) - (o * e4); v = o;
        io[c] = wet != 1.0f ? (v * wet) + (dry * (1.0f - wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
