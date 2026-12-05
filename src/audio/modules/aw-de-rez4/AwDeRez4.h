#pragma once
/* DEREZ4 (MESURES §426) — Airwindows' DeRez4 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DeRez4: a sample-rate reducer by linear interpolation between held points, framed by Bezier-curve filters —
 * « Brillance » a lowpass drawn through the curve, « Basses » a curve taken out (the lows thinned), both twice.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeRez4 {
  enum { P_DOWNREZ, P_BRIGHT, P_BASSIS, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hm[2][9], lm[2][9]; float pCycle, pA[2], pB[2];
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
  // DeRez4's Bezier stage: an accumulator sampled every 1/derez samples, three of its points drawn as a Bezier curve.
  // st: cycle, A[2], B[2], C[2], D[2]. Returns the curve of each side through cL/cR.
  static inline void bezStage(float* st, float derez, float trim, float inScale, float l, float r, float& cL, float& cR) {
    st[0] += derez;
    st[1] += l * inScale * derez; st[2] += r * inScale * derez;
    if (st[0] > trim) {
      for (int c = 0; c < 2; c++) {
        st[7 + c] = st[5 + c]; st[5 + c] = st[3 + c]; st[3 + c] = st[1 + c] * (0.5f - (derez * 0.082f)); st[1 + c] = 0.0f;
      }
      st[0] = 0.0f;
    }
    const float X = st[0], Y = 1.0f - X;
    cL = st[5] + (st[7] * Y * Y) + (st[5] * 2.0f * Y * X) + (st[3] * X * X);
    cR = st[6] + (st[8] * Y * Y) + (st[6] * 2.0f * Y * X) + (st[4] * X * X);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float downrez = s->p[P_DOWNREZ]; (void)downrez;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    const float bassis = s->p[P_BASSIS]; (void)bassis;
    const float output = s->p[P_OUTPUT]; (void)output;
    float Sderez = powf(downrez, 2.0f + overallscale);
    int stepped = 999999; if (Sderez > 0.000001f) stepped = (int)(1.0f / Sderez);
    if (Sderez > 0.0f) Sderez = 0.99999999f / (float)stepped;
    const float Strim = 1.0f - (Sderez * ((float)stepped / ((float)stepped + 1.0f)));
    float brightD = (1.0f - (bright * bright)) * 4.0f * overallscale;
    stepped = 999999;
    if (brightD > 1.0f) { stepped = (int)brightD; brightD = 0.99999999f / (float)stepped; } else brightD = 1.1f;
    const float brightTrim = 1.0f - (brightD * ((float)stepped / ((float)stepped + 1.0f)));
    const float b4 = bassis * bassis * bassis * bassis;
    float bassD = (b4 * 0.25f) / overallscale;
    stepped = 999999; if (bassD > 0.000001f) stepped = (int)(1.0f / bassD);
    if (bassD > 0.0f) bassD = 0.99999999f / (float)stepped;
    const float bassTrim = 1.0f - (bassD * ((float)stepped / ((float)stepped + 1.0f)));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float cL, cR;
      for (int k = 0; k < 2; k++) {
        if (k == 1 && Sderez < 1.0f) {
          z.pCycle += Sderez;
          if (z.pCycle > 0.9999999f) { z.pA[0] = z.pB[0]; z.pB[0] = l; z.pA[1] = z.pB[1]; z.pB[1] = r; z.pCycle = 0.0f; }
          const float X = z.pCycle * Strim;
          if (Sderez > 0.0f) { l = (z.pA[0] + ((z.pB[0] - z.pA[0]) * X)) / Strim; r = (z.pA[1] + ((z.pB[1] - z.pA[1]) * X)) / Strim; }
        }
        if (brightD < 1.0f) {
          bezStage(z.hm[k], brightD, brightTrim, k == 0 ? 0.5f : 1.0f, l, r, cL, cR);
          l = cL / brightTrim; r = cR / brightTrim;
        }
        if (bassD > 0.0f) {
          bezStage(z.lm[k], bassD, bassTrim, 1.0f, l, r, cL, cR);
          l = (l - (cL * 0.5f)) / bassTrim; r = (r - (cR * 0.5f)) / bassTrim;
        }
      }
      if (output < 1.0f) { l *= output; r *= output; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
