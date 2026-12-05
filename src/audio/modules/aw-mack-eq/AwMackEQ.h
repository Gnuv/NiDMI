#pragma once
/* MACKEQ (MESURES §426) — Airwindows' MackEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: MackEQ: a small-desk EQ — a trimmed input through a 19 kHz lowpass and a fifth-power clip, then bass and treble
 * split off by one-pole filters, each boosted and clipped on its own, summed and driven through two more
 * lowpass-and-clip stages.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwMackEQ {
  enum { P_TRIM, P_HI, P_LO, P_GAIN, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bq[4][2][4]; float iir[2][6];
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
  struct Lp2 { float a0, a1, a2, b1, b2; };
  static inline Lp2 lp2Make(float f, float q) {
    Lp2 c; const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / q + K * K);
    c.a0 = K * K * norm; c.a1 = 2.0f * c.a0; c.a2 = c.a0;
    c.b1 = 2.0f * (K * K - 1.0f) * norm; c.b2 = (1.0f - K / q + K * K) * norm;
    return c;
  }
  static inline float df1(const Lp2& c, float* s, float x) {
    const float o = (c.a0 * x) + (c.a1 * s[0]) + (c.a2 * s[1]) - (c.b1 * s[2]) - (c.b2 * s[3]);
    s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = o;
    return o;
  }
  static inline float mackClip(float v) {
    if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
    const float v2 = v * v;
    return v - (v2 * v2 * v * 0.1768f);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float trim = s->p[P_TRIM]; (void)trim;
    const float hi = s->p[P_HI]; (void)hi;
    const float lo = s->p[P_LO]; (void)lo;
    const float gain = s->p[P_GAIN]; (void)gain;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float inTrim = trim * 10.0f; inTrim *= inTrim;
    const float gainHigh = hi * hi * 4.0f, outHigh = sqrtf(hi);
    const float gainBass = lo * lo * 4.0f, outBass = sqrtf(lo);
    const float aA = 0.001860867f / overallscale, aB = 0.000287496f / overallscale;
    const float bm = 0.159f / overallscale, mh = 0.236f / overallscale;
    const float fq = 19160.0f / s->rate;
    const Lp2 f[4] = {lp2Make(fq, 0.431684981684982f), lp2Make(fq, 1.1582298f),
                      lp2Make(fq, 0.657027382751269f), lp2Make(fq, 1.076210852946577f)};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float* ii = z.iir[c];
        ii[0] = (ii[0] * (1.0f - aA)) + (dry * aA);
        float v = (dry - ii[0]) * inTrim;
        v = mackClip(df1(f[0], z.bq[0][c], v));
        v = df1(f[1], z.bq[1][c], v);
        ii[1] = (ii[1] * (1.0f - aB)) + (v * aB);
        v -= ii[1];
        ii[2] = (ii[2] * (1.0f - bm)) + (v * bm);
        float bass = ii[2];
        float midS = v - bass;
        bass = mackClip(bass * gainBass);
        ii[3] = (ii[3] * (1.0f - bm)) + (bass * bm);
        bass = ii[3];
        ii[4] = (ii[4] * (1.0f - mh)) + (midS * mh);
        float high = midS - ii[4];
        midS = ii[4];
        ii[5] = (ii[5] * (1.0f - mh)) + (high * mh);
        high -= ii[5];
        high = mackClip(high * gainHigh);
        v = ((bass * outBass) + midS + (high * outHigh)) * 4.0f;
        v = mackClip(df1(f[2], z.bq[2][c], v));
        v = df1(f[3], z.bq[3][c], v) * gain;
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
