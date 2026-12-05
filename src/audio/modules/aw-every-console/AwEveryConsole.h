#pragma once
/* EVERYCONSOLE (MESURES §426) — Airwindows' EveryConsole (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: EveryConsole: the console curves of the family in one place, chosen by type — the original channel and buss
 * (x ∓ x³), sine and arcsine, their crude parabolic forms, Console7 channel and buss, the polynomial sine and
 * arcsine, ConsoleZero channel and buss — between an input and an output trim.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwEveryConsole {
  enum { P_TYPE, P_IN_TRIM, P_OUT_TRIM, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float unused;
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
  static inline float evcCurve(int t, float x) {
    float h, f;
    switch (t) {
      case 0: h = x * 0.83f; f = fabsf(h); return x - (h * f * f);
      case 1: h = x * 0.885f; f = fabsf(h); return x + (h * f * f);
      case 2: if (x > 1.5707963f) x = 1.5707963f; if (x < -1.5707963f) x = -1.5707963f; return sinf(x);
      case 3: if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f; return asinf(x);
      case 4:
        if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - ((1.0f - x) * (1.0f - x));
        if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + ((1.0f + x) * (1.0f + x));
        return x;
      case 5:
        if (x > 1.0f) x = 1.0f; else if (x > 0.0f) x = 1.0f - sqrtf(1.0f - x);
        if (x < -1.0f) x = -1.0f; else if (x < 0.0f) x = -1.0f + sqrtf(1.0f + x);
        return x;
      case 6:
        if (x > 1.097f) x = 1.097f; if (x < -1.097f) x = -1.097f;
        return ((sinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x))) * 0.8f) + (sinf(x) * 0.2f);
      case 7:
        if (x > 1.0f) x = 1.0f; if (x < -1.0f) x = -1.0f;
        return ((asinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x))) * 0.618033988749895f) + (asinf(x) * 0.381966011250105f);
      case 8: { const float x2 = x * x, x3 = x2 * x, x5 = x3 * x2, x7 = x5 * x2, x9 = x7 * x2;
        return x + ((x5 / 128.0f) + (x9 / 262144.0f)) - ((x3 / 8.0f) + (x7 / 4096.0f)); }
      case 9: { const float x2 = x * x, x3 = x2 * x, x5 = x3 * x2, x7 = x5 * x2, x9 = x7 * x2;
        return x + (x3 / 4.0f) + (x5 / 8.0f) + (x7 / 16.0f) + (x9 / 32.0f); }
      case 10:
        if (x > 1.4137166941154f) x = 1.4137166941154f; if (x < -1.4137166941154f) x = -1.4137166941154f;
        return x > 0.0f ? (x / 2.0f) * (2.8274333882308f - x) : -(x / -2.0f) * (2.8274333882308f + x);
      default:
        if (x > 2.8f) x = 2.8f; if (x < -2.8f) x = -2.8f;
        return x > 0.0f ? (x * 2.0f) / (3.0f - x) : -(x * -2.0f) / (3.0f + x);
    }
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float type = s->p[P_TYPE]; (void)type;
    const float in_trim = s->p[P_IN_TRIM]; (void)in_trim;
    const float out_trim = s->p[P_OUT_TRIM]; (void)out_trim;
    int t = (int)(type + 0.5f); if (t < 0) t = 0; if (t > 11) t = 11;
    const float inT = in_trim * 2.0f, outT = out_trim * 2.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = evcCurve(t, l * inT) * outT;
      r = evcCurve(t, r * inT) * outT;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
