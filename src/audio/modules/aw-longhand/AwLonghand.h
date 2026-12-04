#pragma once
/* LONGHAND (MESURES §424) — Airwindows' Longhand (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a wavefolder written as the long Taylor series of the sine, to the 21st power — past its
 * range the series itself folds the wave back.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwLonghand {
  enum { P_INPUT, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
  static inline float longhand(float x) {
    const float X = x * x; float t = x * X; float y = x;
    y -= t * 0.16666666666666666f; t *= X;
    y += t * 0.00833333333333333f; t *= X;
    y -= t * 0.00019841269841269841f; t *= X;
    y += t * 0.0000027557319223985891f; t *= X;
    y -= t * 0.000000025052108385441719f; t *= X;
    y += t * 1.6059043836821615e-10f; t *= X;
    y -= t * 7.6471637318198165e-13f; t *= X;
    y += t * 2.8114572543455208e-15f; t *= X;
    y -= t * 8.2206352466243297e-18f; t *= X;
    y += t * 1.9572941063391261e-20f;
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float g = input * input * 7.72f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l);
      r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
      const float dryL = l * g, dryR = r * g;
      l = longhand(l * g) * output; r = longhand(r * g) * output;
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
