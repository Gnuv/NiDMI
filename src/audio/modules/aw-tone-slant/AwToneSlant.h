#pragma once
/* TONESLANT (MESURES §419) — Airwindows' ToneSlant (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a tilt of the tone — the sound minus twice its average over 1 to 100 taps (a triangular
 * window), added back by « Aigus » from −1 to +1.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwToneSlant {
  enum { P_VOICING, P_HIGHS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bL[102], bR[102]; float f[102];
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
  static inline float side(float x, float* b, const float* f, int taps, float slant) {
    for (int k = taps; k >= 0; k--) b[k + 1] = b[k];
    b[0] = x;
    float acc = x * f[0];
    for (int k = 1; k < taps; k++) acc += b[k] * f[k];
    return x + (x - acc * 2.0f) * slant;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float voicing = s->p[P_VOICING]; (void)voicing;
    const float highs = s->p[P_HIGHS]; (void)highs;
    int taps = (int)lrintf(voicing); if (taps < 1) taps = 1; if (taps > 100) taps = 100;
    const float n = (float)taps;
    z.f[0] = 1.0f / n;
    for (int k = 1; k < 102; k++) {
      if (k <= taps) z.f[k] = (1.0f - k / n) / n;
      else { z.bL[k] = 0.0f; z.bR[k] = 0.0f; }   // blank the unused taps: no pop when they return
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.bL, z.f, taps, highs);
      r = side(r, z.bR, z.f, taps, highs);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
