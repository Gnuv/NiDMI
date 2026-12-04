#pragma once
/* PEARLITEEQ (MESURES §419) — Airwindows' PearLiteEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a four-band EQ of « pear » filters — three cascades of eight slew-aware one-poles split the
 * sound into highs, high mids, low mids and bass, each at its own level.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPearLiteEQ {
  enum { P_HIGH, P_HMID, P_LMID, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][3][8][2];   // side, band, stage, {sample, slew}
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
  static inline float pear(float x, float* sv, float f) {
    const float slew = ((x - sv[0]) + sv[1]) * f * 0.5f;
    sv[0] = f * x + (1.0f - f) * (sv[0] + sv[1]);
    sv[1] = slew;
    return sv[0];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high = s->p[P_HIGH]; (void)high;
    const float hmid = s->p[P_HMID]; (void)hmid;
    const float lmid = s->p[P_LMID]; (void)lmid;
    const float bass = s->p[P_BASS]; (void)bass;
    const float top = sqrtf(high + 0.5f);
    const float lv[3] = {sqrtf(hmid + 0.5f), sqrtf(lmid + 0.5f), sqrtf(bass + 0.5f)};
    const float ff = sqrtf(overallscale) + overallscale * 0.5f;
    const float fr[3] = {powf(0.564f, ff + 0.85f), powf(0.564f, ff + 4.1f), powf(0.564f, ff + 7.1f)};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int k = 0; k < 2; k++) {
        for (int stg = 0; stg < 8; stg++) {
          const float a = pear(x[k], z.st[k][0][stg], fr[0]);
          x[k] -= a;
          const float b = pear(a, z.st[k][1][stg], fr[1]);
          const float c = pear(b, z.st[k][2][stg], fr[2]);
          x[k] = x[k] * top + (a - b) * lv[0] + (b - c) * lv[1] + c * lv[2];
        }
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
