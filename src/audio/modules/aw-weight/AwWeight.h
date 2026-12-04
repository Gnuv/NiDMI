#pragma once
/* WEIGHT (MESURES §419) — Airwindows' Weight (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a weight under the sound — eight stacked trend-following (Holt) low-passes at 20 to 120 Hz,
 * their sum added to the dry sound.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwWeight {
  enum { P_FREQ, P_WEIGHT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float prevL[8], trendL[8], prevR[8], trendR[8];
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
  static inline float side(float x, float* prev, float* trend, float alpha, float beta, float out) {
    const float dry = x;
    for (int k = 0; k < 8; k++) {
      const float t = beta * (x - prev[k]) + (0.999f - beta) * trend[k];
      const float forecast = prev[k] + trend[k];
      x = alpha * x + (0.999f - alpha) * forecast;
      prev[k] = x; trend[k] = t;
    }
    return x * out + dry;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float weight = s->p[P_WEIGHT]; (void)weight;
    const float target = ((freq - 20.0f) / 100.0f + 0.53f) * 0.2f / sqrtf(overallscale);
    float alpha = powf(target, 4.0f);
    const float res = weight * 0.05f + 0.2f;
    const float beta = alpha * res * res;
    alpha += (1.0f - beta) * target * target * target;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.prevL, z.trendL, alpha, beta, weight);
      r = side(r, z.prevR, z.trendR, alpha, beta, weight);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
