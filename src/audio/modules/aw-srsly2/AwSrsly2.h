#pragma once
/* SRSLY2 (MESURES §426) — Airwindows' Srsly2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Srsly2: a psychoacoustic stereo widener — resonant bandpasses shape the mid (2, 7 and 10 kHz), the side (3 and
 * 5 kHz) and each side isolated from the mid (3 and 7 kHz), the result added inside a sine/arcsine frame.
 * Here the mid and side levels are set too (Center, Space), the side sine-saturated.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSrsly2 {
  enum { P_CENTER, P_SPACE, P_LEVEL, P_Q, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float m2[2], m7[2], m10[2], s3[2], s5[2], l3[2], l7[2], r3[2], r7[2];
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
  struct SrBp { float a0, b1, b2; };
  static inline SrBp srBp(float f, float q) {
    SrBp c; const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / q + K * K);
    c.a0 = K / q * norm; c.b1 = 2.0f * (K * K - 1.0f) * norm; c.b2 = (1.0f - K / q + K * K) * norm;
    return c;
  }
  static inline float srRun(const SrBp& c, float* s, float x) {
    const float t = (x * c.a0) + s[0];
    s[0] = (-t * c.b1) + s[1];
    s[1] = (x * -c.a0) - (t * c.b2);
    return t;
  }
  static inline float srRunNl(const SrBp& c, float* s, float x, float nl) {
    float a = fabsf(c.a0 * (1.0f + (x * nl))); if (a > 1.0f) a = 1.0f;
    const float t = (x * a) + s[0];
    s[0] = (-t * c.b1) + s[1];
    s[1] = (x * -a) - (t * c.b2);
    return t;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float center = s->p[P_CENTER]; (void)center;
    const float space = s->p[P_SPACE]; (void)space;
    const float level = s->p[P_LEVEL]; (void)level;
    const float q = s->p[P_Q]; (void)q;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float sr = s->rate; if (sr < 22000.0f) sr = 22000.0f;
    const float qq = q + 0.25f;
    const float fM = (15.0f - (center * 10.0f)) * qq, fS = (21.0f - (space * 15.0f)) * qq;
    const SrBp M2 = srBp(2000.0f / sr, fM * 0.25f), M7 = srBp(7000.0f / sr, fM), M10 = srBp(10000.0f / sr, fM);
    const SrBp S3 = srBp(3000.0f / sr, fM), S5 = srBp(5000.0f / sr, fM);
    const SrBp B3 = srBp(3000.0f / sr, fS), B7 = srBp(7000.0f / sr, fS);
    const float depthM = center * center * 2.0f, depthS = space * space * 2.0f;
    float gainM = center * 2.0f, gainS = space * 2.0f;
    if (gainS > 1.0f) { gainM /= gainS;  }
    if (gainM > 1.0f) gainM = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      const float sl = sinf(l), sr2 = sinf(r);
      float mid = sl + sr2;
      const float rawmid = mid * 0.5f;
      float side = sl - sr2;
      const float boostside = side * depthS;
      const float m2v = srRun(M2, z.m2, mid);
      const float m7v = -srRun(M7, z.m7, mid) * 2.0f;
      const float m10v = -srRun(M10, z.m10, mid) * 2.0f;
      const float s3v = srRun(S3, z.s3, side) * 2.0f;
      const float s5v = -srRun(S5, z.s5, side) * 5.0f;
      mid = (m2v + m7v + m10v) * depthM;
      side = (s3v + s5v + boostside) * depthS;
      const float isoL = sl - rawmid, isoR = sr2 - rawmid;
      const float L3 = srRun(B3, z.l3, isoL), R3 = srRun(B3, z.r3, isoR);
      const float L7 = srRun(B7, z.l7, isoL) * 3.0f, R7 = srRun(B7, z.r7, isoR) * 3.0f;
      const float pl = ((mid + side) / 2.0f) + ((L3 + L7) * depthS);
      const float pr = ((mid - side) / 2.0f) + ((R3 + R7) * depthS);
      const float om = (sl + sr2) * gainM;
      float os = (sl - sr2) * gainS;
      if (os > 1.57079633f) os = 1.57079633f; if (os < -1.57079633f) os = -1.57079633f;
      os = sinf(os) * gainS;
      float ol = ((om + os) / 2.0f) + pl, orr = ((om - os) / 2.0f) + pr;
      if (level < 1.0f) { ol *= level; orr *= level; }
      if (ol > 1.0f) ol = 1.0f; if (ol < -1.0f) ol = -1.0f;
      if (orr > 1.0f) orr = 1.0f; if (orr < -1.0f) orr = -1.0f;
      l = (asinf(ol) * dry_wet) + (dl * (1.0f - dry_wet));
      r = (asinf(orr) * dry_wet) + (dr * (1.0f - dry_wet));
      out[0][i] = l; out[1][i] = r;
    }
  }
};
