#pragma once
/* SWEETEN (MESURES §419) — Airwindows' Sweeten (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a second harmonic taken away — the square of the sound, averaged before and after (more at
 * high rates), trimmed by a power of two and subtracted.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSweeten {
  enum { P_SWEETEN, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float savg[16];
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
  static inline float avg(float x, float* a, int n) { for (int k = 0; k < n; k++) { const float v = x; x = (x + a[k]) * 0.5f; a[k] = v; } return x; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float sweeten = s->p[P_SWEETEN]; (void)sweeten;
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    int bits = 10 - (int)floorf(sweeten * 10.0f + 0.001f); if (bits < 0) bits = 0;
    float sweet = 1.0f; for (int b = 0; b < bits; b++) sweet *= 0.5f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float v = avg(l, z.savg, cycleEnd); v = avg(v * v * sweet, z.savg + 4, cycleEnd); l -= v;
      v = avg(r, z.savg + 8, cycleEnd); v = avg(v * v * sweet, z.savg + 12, cycleEnd); r -= v;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
