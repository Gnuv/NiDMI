#pragma once
/* HIPCRUSH (MESURES §426) — Airwindows' HipCrush (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: HipCrush: three resonant bandpasses (high, mid, low) summed in place of the signal — each band split into two
 * golden-ratio biquads with a bit crusher between them (negative Crush rounds, positive truncates).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHipCrush {
  enum { P_HI_FREQ, P_HIGH, P_HI_CRUSH, P_MID_FREQ, P_MID, P_MID_CRUSH, P_LO_FREQ, P_LOW, P_LO_CRUSH, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[3][2][4];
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
  struct HcBand { float level, bit, a0, b1, b2, c0, d1, d2; };
  static inline HcBand hcBand(float fq, float gn, float cr, float lo, float span, float minf, float rate) {
    HcBand b;
    const float f2 = fq * fq * fq;
    float f = ((f2 * span) + lo) / rate;
    if (f < minf) f = minf;
    b.bit = (cr * 2.0f) - 1.0f;
    const float ig = 1.0f - gn;
    b.level = (1.0f - (ig * ig)) * 1.618033988749895f;
    const float rs = (gn + 0.618033988749895f) * (gn + 0.618033988749895f);
    const float K = tanf(3.14159265f * f);
    float q = rs * 0.618033988749895f;
    float norm = 1.0f / (1.0f + K / q + K * K);
    b.a0 = K / q * norm; b.b1 = 2.0f * (K * K - 1.0f) * norm; b.b2 = (1.0f - K / q + K * K) * norm;
    q = rs * 1.618033988749895f;
    norm = 1.0f / (1.0f + K / q + K * K);
    b.c0 = K / q * norm; b.d1 = 2.0f * (K * K - 1.0f) * norm; b.d2 = (1.0f - K / q + K * K) * norm;
    return b;
  }
  static inline float hcRun(const HcBand& b, float* s, float x) {
    float o = x * fabsf(b.level);
    float t = (o * b.a0) + s[0];
    s[0] = s[1] - (t * b.b1);
    s[1] = (o * -b.a0) - (t * b.b2);
    o = t;
    if (b.bit != 0.0f) {
      const bool gate = b.bit < 0.0f;
      float e = (1.0f - fabsf(b.bit)) * 16.0f;
      if (e < 0.5f) e = 0.5f; if (e > 16.0f) e = 16.0f;
      const float bf = powf(2.0f, e);
      o = floorf((o * bf) + (gate ? 0.5f / bf : 0.0f)) / bf;
    }
    t = (o * b.c0) + s[2];
    s[2] = s[3] - (t * b.d1);
    s[3] = (o * -b.c0) - (t * b.d2);
    return t * b.level;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float hi_freq = s->p[P_HI_FREQ]; (void)hi_freq;
    const float high = s->p[P_HIGH]; (void)high;
    const float hi_crush = s->p[P_HI_CRUSH]; (void)hi_crush;
    const float mid_freq = s->p[P_MID_FREQ]; (void)mid_freq;
    const float mid = s->p[P_MID]; (void)mid;
    const float mid_crush = s->p[P_MID_CRUSH]; (void)mid_crush;
    const float lo_freq = s->p[P_LO_FREQ]; (void)lo_freq;
    const float low = s->p[P_LOW]; (void)low;
    const float lo_crush = s->p[P_LO_CRUSH]; (void)lo_crush;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const HcBand bd[3] = {
      hcBand(hi_freq, high, hi_crush, 1000.0f, 16000.0f, 0.0001f, s->rate),
      hcBand(mid_freq, mid, mid_crush, 300.0f, 7000.0f, 0.0001f, s->rate),
      hcBand(lo_freq, low, lo_crush, 20.0f, 3000.0f, 0.00001f, s->rate)};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float p = 0.0f;
        for (int k = 0; k < 3; k++) p += hcRun(bd[k], z.st[k][c], io[c]);
        io[c] = (io[c] * (1.0f - dry_wet)) + (p * dry_wet);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
