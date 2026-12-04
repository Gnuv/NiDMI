#pragma once
/* HULL (MESURES §426) — Airwindows' Hull (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a filter of averages: a short average sharpened against a long one, then averaged again — dark
 * one way, bright (what it removes) the other.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHull {
  enum { P_FREQ, P_BRIGHT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][4005], cc[2][105], sumA[2], sumB[2], sumC[2]; int bp, cp, lA, lB, lC, recount;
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
    z.bp = 1; z.cp = 1; z.lA = z.lB = z.lC = -1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    float os96 = s->rate / 96000.0f; if (os96 > 1.0f) os96 = 1.0f;
    const float hs = freq * freq * freq * os96;
    const int limitA = (int)((hs * 2000.0f) + 1.0f), limitB = (int)((hs * 1000.0f) + 1.0f), limitC = (int)(sqrtf(hs * 2000.0f) + 1.0f);
    const float divA = 1.0f / limitA, divB = 1.0f / limitB, divC = 1.0f / limitC;
    const float wet = -bright;
    if (limitA != z.lA || limitB != z.lB || limitC != z.lC) { z.lA = limitA; z.lB = limitB; z.lC = limitC; z.recount = 0; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.bp--; if (z.bp < 0) z.bp += 2000;
      z.cp--; if (z.cp < 0) z.cp += 50;
      const bool full = z.recount-- <= 0;
      if (full) z.recount = 2000;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* b = z.b[c];
        b[z.bp] = b[z.bp + 2000] = x[c];
        if (full) {
          z.sumA[c] = z.sumB[c] = 0.0f;
          for (int k = 0; k < limitB; k++) z.sumB[c] += b[z.bp + k];
          for (int k = 0; k < limitA; k++) z.sumA[c] += b[z.bp + k];
        } else {
          z.sumA[c] += b[z.bp] - b[z.bp + limitA];
          z.sumB[c] += b[z.bp] - b[z.bp + limitB];
        }
        const float lo = z.sumA[c] * divA, sh = z.sumB[c] * divB;
        float* q = z.cc[c];
        q[z.cp] = q[z.cp + 50] = sh + (sh - lo);
        if (full) { z.sumC[c] = 0.0f; for (int k = 0; k < limitC; k++) z.sumC[c] += q[z.cp + k]; }
        else z.sumC[c] += q[z.cp] - q[z.cp + limitC];
        const float st = z.sumC[c] * divC;
        if (wet > 0.0f) x[c] = (st * wet) + (d[c] * (1.0f - wet));
        else x[c] = ((x[c] - st) * fabsf(wet)) + (d[c] * (1.0f + wet));
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
