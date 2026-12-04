#pragma once
/* HOMBRE (MESURES §426) — Airwindows' Hombre (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Hombre: the voicing of an old tape machine's playback — two comb-like taps whose spacing glides with
 * « Voicing », one added, one taken away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHombre {
  enum { P_VOICING, P_AMOUNT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[2][4001]; float slide; int gcount;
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
    z.slide = 0.421f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float voicing = s->p[P_VOICING]; (void)voicing;
    const float amount = s->p[P_AMOUNT]; (void)amount;
    const int wA = (int)(1.0f * overallscale), wB = (int)(7.0f * overallscale);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.slide = (z.slide * 0.9997f) + (voicing * 0.0003f);
      float oA = ((z.slide * z.slide) * 77.0f) + 3.2f;
      float oB = (3.85f * oA) + 41.0f;
      oA *= overallscale; oB *= overallscale;
      if (z.gcount < 1 || z.gcount > 2000) z.gcount = 2000;
      const int ca = (int)(z.gcount + floorf(oA)), cb = (int)(z.gcount + floorf(oB));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* p = z.buf[c]; const float d = io[c]; float x = d;
        p[z.gcount + 2000] = p[z.gcount] = x;
        float t = p[ca] * 0.391f + p[ca + wA] + p[ca + wA + wA] * 0.391f;
        x += t * 0.274f;
        t = p[cb] * 0.918f + p[cb + wB] + p[cb + wB + wB] * 0.918f;
        x -= t * 0.629f;
        x /= 4.0f;
        io[c] = amount != 1.0f ? (x * amount) + (d * (1.0f - amount)) : x;
      }
      z.gcount--;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
