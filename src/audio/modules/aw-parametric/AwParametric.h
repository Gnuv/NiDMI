#pragma once
/* PARAMETRIC (MESURES §426) — Airwindows' Parametric (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Parametric: a three-band parallel EQ (treble, high mid, low mid) — each band a sixth-order Butterworth-shaped
 * bandpass of three biquads whose input gain follows the signal (its « nonlin », the band’s level), added to
 * the dry signal; cut below the middle, boost above it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwParametric {
  enum { P_TR_FREQ, P_TREBLE, P_TR_RESO, P_HM_FREQ, P_HIGH_MID, P_HM_RESO, P_LM_FREQ, P_LOW_MID, P_LM_RESO, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[3][2][6];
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
  struct PmBand { float level, nl, a[3], b1[3], b2[3]; };
  static inline PmBand pmBand(float fq, float gn, float rs, float lo, float span, float minf, float rate) {
    PmBand b;
    float f = ((fq * fq * fq * span) + lo) / rate;
    if (f < minf) f = minf;
    b.nl = gn;
    b.level = (gn * 2.0f) - 1.0f;
    if (b.level > 0.0f) b.level *= 2.0f;
    const float ir = 1.0f - rs;
    const float reso = ((0.5f + (gn * 0.5f) + sqrtf(f)) - (1.0f - (ir * ir))) + 0.5f + (gn * 0.5f);
    const float K = tanf(3.14159265f * f);
    static const float QM[3] = {1.93185165f, 0.70710678f, 0.51763809f};
    for (int k = 0; k < 3; k++) {
      const float q = reso * QM[k];
      const float norm = 1.0f / (1.0f + K / q + K * K);
      b.a[k] = K / q * norm; b.b1[k] = 2.0f * (K * K - 1.0f) * norm; b.b2[k] = (1.0f - K / q + K * K) * norm;
    }
    return b;
  }
  static inline float pmRun(const PmBand& b, float* s, float x) {
    float o = x * fabsf(b.level);
    for (int k = 0; k < 3; k++) {
      float dis = fabsf(b.a[k] * (1.0f + (o * b.nl)));
      if (dis > 1.0f) dis = 1.0f;
      const float t = (o * dis) + s[2 * k];
      s[2 * k] = s[2 * k + 1] - (t * b.b1[k]);
      s[2 * k + 1] = (o * -dis) - (t * b.b2[k]);
      o = t;
    }
    o *= b.level;
    if (b.level > 1.0f) o *= b.level;
    return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float tr_freq = s->p[P_TR_FREQ]; (void)tr_freq;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float tr_reso = s->p[P_TR_RESO]; (void)tr_reso;
    const float hm_freq = s->p[P_HM_FREQ]; (void)hm_freq;
    const float high_mid = s->p[P_HIGH_MID]; (void)high_mid;
    const float hm_reso = s->p[P_HM_RESO]; (void)hm_reso;
    const float lm_freq = s->p[P_LM_FREQ]; (void)lm_freq;
    const float low_mid = s->p[P_LOW_MID]; (void)low_mid;
    const float lm_reso = s->p[P_LM_RESO]; (void)lm_reso;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const PmBand bd[3] = {
      pmBand(tr_freq, treble, tr_reso, 1500.0f, 14500.0f, 0.0001f, s->rate),
      pmBand(hm_freq, high_mid, hm_reso, 600.0f, 6400.0f, 0.0001f, s->rate),
      pmBand(lm_freq, low_mid, lm_reso, 20.0f, 2200.0f, 0.00001f, s->rate)};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float p = 0.0f;
        for (int k = 0; k < 3; k++) p += pmRun(bd[k], z.st[k][c], io[c]);
        io[c] += p * dry_wet;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
