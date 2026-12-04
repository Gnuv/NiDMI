#pragma once
/* SAMPLEDELAY (MESURES §417) — Airwindows' SampleDelay (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a
 * delay set in milliseconds, plus whole samples, plus a fraction of one — to time-align, comb, or flip a copy
 * against the dry. « Inversé/mélange »: −1 the delayed copy inverted, 0 dry only, 1 the copy only. An EXTERNAL (Gaël
 * 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float lines (2 × 16 386, 128 KB in the PSRAM create() is given), the
 * knobs as it displays them (ms 0-100, samples 0-10). */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSampleDelay {
  enum { P_MS, P_SAMPLES, P_SUBSAMPLE, P_PHASE, P_COUNT };
  static constexpr int MAXTIME = 16384;
  struct State { float p[P_COUNT]; float rate; int gcount; float pL[MAXTIME + 2], pR[MAXTIME + 2]; };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    memset(s->pL, 0, sizeof s->pL);
    memset(s->pR, 0, sizeof s->pR);
    s->gcount = 0;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline int wrap(int c) { return c - (c > MAXTIME ? MAXTIME + 1 : 0); }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float coarse = s->p[P_MS] * 0.001f * s->rate;      // A·4410·overallscale = ms · rate / 1000
    const float fine = floorf(s->p[P_SAMPLES]);
    const float sub = s->p[P_SUBSAMPLE];
    int offset = (int)floorf(coarse + fine);
    if (offset > 16380) offset = 16380;
    if (offset < 0) offset = 0;
    const float phase = s->p[P_PHASE];
    const float dryLevel = 1.0f - fabsf(phase);
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      if (s->gcount < 0 || s->gcount > MAXTIME) s->gcount = MAXTIME;
      int c = s->gcount;
      s->pL[c] = dryL;
      s->pR[c] = dryR;
      c += offset;
      float l = s->pL[wrap(c)] * (1.0f - sub) + s->pL[wrap(c + 1)] * sub;
      float r = s->pR[wrap(c)] * (1.0f - sub) + s->pR[wrap(c + 1)] * sub;
      s->gcount--;
      if (phase < 1.0f) { l *= phase; r *= phase; }
      if (dryLevel > 0.0f) { l += dryL * dryLevel; r += dryR * dryLevel; }
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
