#pragma once
/* AIR (MESURES §426) — Airwindows' Air (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Air: three « taps » of brightness — each a pair of even/odd difference accumulators running at 1, 1/2 and 1/3 of
 * the rate (around 22, 11 and 15 kHz at 44.1), each boosted or cut by its own bipolar control; « Q » how much they
 * ring.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAir {
  enum { P_HI, P_TRIPLET, P_AIR, P_FILTER_Q, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ta[2][3], tb[2][3], tc[2][3]; float tri[2][5]; int count; bool flipA, flipB, flop;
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
  // One air tap: an even/odd pair of accumulators of the difference from the last sample it saw.
  static inline float airTap(float* t, float v, bool even, float intensity, float q) {
    float f = t[0] - v;                // t: prev, even, odd
    if (even) { t[1] += f; t[2] -= f; f = t[1] * intensity; }
    else { t[2] += f; t[1] -= f; f = t[2] * intensity; }
    t[2] = (t[2] - ((t[2] - t[1]) / 256.0f)) / q;
    t[1] = (t[1] - ((t[1] - t[2]) / 256.0f)) / q;
    t[0] = v;
    return f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float hi = s->p[P_HI]; (void)hi;
    const float triplet = s->p[P_TRIPLET]; (void)triplet;
    const float air = s->p[P_AIR]; (void)air;
    const float filter_q = s->p[P_FILTER_Q]; (void)filter_q;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float hv = (hi * 2.0f) - 1.0f, tv = (triplet * 2.0f) - 1.0f, av = (air * 2.0f) - 1.0f;
    const float hiI = -(hv * hv * hv) * 2.0f, triI = -(tv * tv * tv), airI = -(av * av * av) / 2.0f;
    const float q = 2.1f - filter_q;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.count < 1 || z.count > 3) z.count = 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = io[c], corr = 0.0f;
        float* t = z.tri[c];          // prev, mid, A, B, C
        float tf = t[0] - v;
        const int plus = z.count + 1, minus = z.count == 1 ? 4 : z.count;  // 1: A+ C-, 2: B+ A-, 3: C+ B-
        t[plus] += tf; t[minus] -= tf; tf = t[plus] * triI;
        t[0] = t[1]; t[1] = v;
        t[2] /= q; t[3] /= q; t[4] /= q;
        corr += tf;
        if (z.flop) corr += airTap(z.ta[c], v, z.flipA, airI, q);
        else corr += airTap(z.tb[c], v, z.flipB, airI, q);
        corr += airTap(z.tc[c], v, z.flop, hiI, q);
        v += corr;
        if (output < 1.0f) v *= output;
        io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
      }
      z.count++;
      if (z.flop) z.flipA = !z.flipA; else z.flipB = !z.flipB;
      z.flop = !z.flop;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
