#pragma once
/* DUSTBUNNY (MESURES §424) — Airwindows' DustBunny (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: dust in the bits: a sample whose low mantissa bits under a mask are all zero is dropped, then
 * an antialiasing smooths what is left — crackle and fizz.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDustBunny {
  enum { P_BUNNY, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last3[2], last2[2], last1[2], halfway[2], halfDry[2], halfDiff[2], a[2], b[2], c[2], diff[2], prevDiff[2]; bool flip[2];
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
  static inline uint32_t dbBits(float x) { union { float f; uint32_t u; } v; v.f = x; return v.u; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float bunny = s->p[P_BUNNY]; (void)bunny;
    uint32_t mask = (uint32_t)(powf(1.255f - bunny, 5.0f) * 1000.0f);
    mask = mask * mask;
    const float decay = 0.915965594177219015f, tweak = 0.0414213562373095048801688f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        float in = x[ch];
        const float dry = in;
        z.halfDry[ch] = z.halfway[ch] = (in + z.last1[ch] + (-z.last2[ch] + z.last3[ch]) * tweak) / 2.0f;
        z.last3[ch] = z.last2[ch]; z.last2[ch] = z.last1[ch]; z.last1[ch] = in;
        if ((dbBits(z.halfway[ch]) & mask) == 0) z.halfway[ch] = 0.0f;
        z.c[ch] = z.halfway[ch] - z.halfDry[ch];
        if (z.flip[ch]) { z.a[ch] *= decay; z.b[ch] *= decay; z.a[ch] += z.c[ch]; z.b[ch] -= z.c[ch]; z.c[ch] = z.a[ch]; }
        else { z.b[ch] *= decay; z.a[ch] *= decay; z.b[ch] += z.c[ch]; z.a[ch] -= z.c[ch]; z.c[ch] = z.b[ch]; }
        z.halfDiff[ch] = z.c[ch] * decay; z.flip[ch] = !z.flip[ch];
        if ((dbBits(in) & mask) == 0) in = 0.0f;
        z.c[ch] = in - dry;
        if (z.flip[ch]) { z.a[ch] *= decay; z.b[ch] *= decay; z.a[ch] += z.c[ch]; z.b[ch] -= z.c[ch]; z.c[ch] = z.a[ch]; }
        else { z.b[ch] *= decay; z.a[ch] *= decay; z.b[ch] += z.c[ch]; z.a[ch] -= z.c[ch]; z.c[ch] = z.b[ch]; }
        z.diff[ch] = z.c[ch] * decay; z.flip[ch] = !z.flip[ch];
        x[ch] = dry + (z.diff[ch] + z.halfDiff[ch] + z.prevDiff[ch]) / 2.5f;
        z.prevDiff[ch] = z.diff[ch] / 2.0f;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
