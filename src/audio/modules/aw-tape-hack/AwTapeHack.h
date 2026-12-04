#pragma once
/* TAPEHACK (MESURES §425) — Airwindows' TapeHack (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the saturation of tape as a sine’s series, clipped where it turns: an input that slams it,
 * an output that sets it back.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTapeHack {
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
  static inline float thk(float x) {
    x = x > 2.305929007734908f ? 2.305929007734908f : (x < -2.305929007734908f ? -2.305929007734908f : x);
    const float a2 = x * x; float e = x * a2;
    x -= e / 6.0f; e *= a2; x += e / 69.0f; e *= a2; x -= e / 2530.08f; e *= a2; x += e / 224985.6f; e *= a2; x -= e / 9979200.0f;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float inputGain = input * 10.0f, outputGain = output * 0.9239f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      l = thk(l * inputGain) * outputGain * dry_wet + dryL * (1.0f - dry_wet);
      r = thk(r * inputGain) * outputGain * dry_wet + dryR * (1.0f - dry_wet);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
