#pragma once
/* HULL2 (MESURES §424) — Airwindows' Hull2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a three-band tone control built from the Hull moving average: treble, mid and bass, each a
 * gain from 0 to 2, the bands summing back to the input at 1.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHull2 {
  enum { P_TREBLE, P_MID, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hull[2][180], hb[2][3]; int hp;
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
    z.hp = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float mid = s->p[P_MID]; (void)mid;
    const float bass = s->p[P_BASS]; (void)bass;
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    const float iirAmount = 0.125f / (float)cycleEnd;
    const int limit = 4 * cycleEnd;
    const float divisor = 2.0f / (float)limit;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      z.hp--; if (z.hp < 0) z.hp += 60;
      const int p = z.hp;
      for (int c = 0; c < 2; c++) {
        float* h = z.hull[c];
        const float dry = x[c];
        h[p] = h[p + 60] = dry;
        float m = 0.0f;
        for (int st = 0; st < 3; st++) {
          const int o = p + st * 20;
          int q = o; m = 0.0f;
          while (q < o + limit / 2) { m += h[q] * divisor; q++; }
          m += m * 0.125f;
          while (q < o + limit) { m -= h[q] * 0.125f * divisor; q++; }
          if (st < 2) h[o + 20] = h[o + 80] = m;
        }
        const float tr = dry - m;
        float bs = m;
        for (int k = 0; k < 3; k++) { z.hb[c][k] = z.hb[c][k] * (1.0f - iirAmount) + bs * iirAmount; bs = z.hb[c][k]; }
        m -= bs;
        x[c] = bs * bass + m * mid + tr * treble;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
