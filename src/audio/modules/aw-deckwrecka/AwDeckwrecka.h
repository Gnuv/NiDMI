#pragma once
/* DECKWRECKA (MESURES §426) — Airwindows' Deckwrecka (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Deckwrecka: a fattening, degraded « head bump » — three cubic-limited integrators fed in turn at random levels,
 * their sum kept off its lows by a 26-pole sub-sonic correction, sine-clipped and blended in by « Ravage ».
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeckwrecka {
  enum { P_WRECK, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hb[2][3]; float hp[2][26]; int bflip; uint32_t seed[2]; bool init;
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

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float wreck = s->p[P_WRECK]; (void)wreck;
    const float wreck2 = wreck * wreck;
    const float hbf = 0.01f / overallscale;
    const float hpa = 0.0000014f / overallscale, alt = 1.0f - hpa;
    if (!z.init) { z.bflip = 1; z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.bflip++; if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;
      const int k = z.bflip - 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
        const float randy = ((float)x / 4294967295.0f) * wreck2;
        float* b = z.hb[c];
        b[k] += io[c] * randy;
        b[k] -= b[k] * b[k] * b[k] * hbf;
        float head = b[0] + b[1] + b[2];
        float t = head, corr = 0.0f;
        for (int i = 0; i < 26; i++) { z.hp[c][i] = (z.hp[c][i] * alt) + (t * hpa); t -= z.hp[c][i]; corr += z.hp[c][i]; }
        head -= corr;
        head *= (1.0f - (wreck2 / 2.0f));
        float br = fabsf(head); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
        head = head > 0.0f ? br : -br;
        io[c] = (io[c] * (1.0f - wreck2)) + (head * wreck2);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
