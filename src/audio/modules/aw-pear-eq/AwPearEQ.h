#pragma once
/* PEAREQ (MESURES §426) — Airwindows' PearEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a six-band EQ of "pear" filters: five slew-tracking lowpasses split the sound into bands, nine times
 * over, each band at its level.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPearEQ {
  enum { P_HIGH, P_HMID, P_MID, P_LMID, P_BASS, P_SUB, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][5][18];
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
    const float high = s->p[P_HIGH]; (void)high;
    const float hmid = s->p[P_HMID]; (void)hmid;
    const float mid = s->p[P_MID]; (void)mid;
    const float lmid = s->p[P_LMID]; (void)lmid;
    const float bass = s->p[P_BASS]; (void)bass;
    const float sub = s->p[P_SUB]; (void)sub;
    const float top = sqrtf(high + 0.5f);
    const float lev[5] = {sqrtf(hmid + 0.5f), sqrtf(mid + 0.5f), sqrtf(lmid + 0.5f), sqrtf(bass + 0.5f), sqrtf(sub + 0.5f)};
    const float ff = sqrtf(overallscale) + (overallscale * 0.5f);
    const float fr[5] = {powf(0.564f, ff + 0.85f), powf(0.564f, ff + 1.9f), powf(0.564f, ff + 4.1f), powf(0.564f, ff + 6.2f), powf(0.564f, ff + 7.7f)};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c];
        for (int k = 0; k < 9; k++) {
          float fig[5];
          for (int b = 0; b < 5; b++) {
            float* s = &z.st[c][b][2 * k];
            const float in = b ? fig[b - 1] : x;
            const float slew = ((in - s[0]) + s[1]) * fr[b] * 0.5f;
            s[0] = fig[b] = (fr[b] * in) + ((1.0f - fr[b]) * (s[0] + s[1]));
            s[1] = slew;
            if (b) fig[b - 1] -= fig[b]; else x -= fig[0];
          }
          x *= top;
          for (int b = 0; b < 5; b++) x += fig[b] * lev[b];
        }
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
