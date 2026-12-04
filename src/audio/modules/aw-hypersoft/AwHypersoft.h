#pragma once
/* HYPERSOFT (MESURES §425) — Airwindows' Hypersoft (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a soft saturation of stacked sines — the more depth, the more harmonics, each faded out as
 * the signal slews (bright: how much).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHypersoft {
  enum { P_INPUT, P_DEPTH, P_BRIGHT, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2];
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
    const float input = s->p[P_INPUT]; (void)input;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    const float output = s->p[P_OUTPUT]; (void)output;
    float inputGain = input * 2.0f;
    if (inputGain > 1.0f) inputGain *= inputGain; else inputGain = 1.0f - (1.0f - inputGain) * (1.0f - inputGain);
    const int stages = (int)(depth * 12.0f) + 2;
    const float brightK = (1.0f - bright) * 0.15f;
    float outputGain = output * 2.0f;
    if (outputGain > 1.0f) outputGain *= outputGain; else outputGain = 1.0f - (1.0f - outputGain) * (1.0f - outputGain);
    outputGain *= 0.68f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l * inputGain, r * inputGain};
      for (int c = 0; c < 2; c++) {
        x[c] = sinf(x[c]); x[c] += sinf(x[c] * 2.0f) / 2.0f;
        for (int k = 2; k < stages; k++) {
          float fade = 1.0f - fabsf((x[c] - z.last[c]) * brightK * (float)(k * k)); if (fade < 0.0f) fade = 0.0f;
          x[c] += (sinf(x[c] * (float)k) / (float)(k * k * k)) * fade;
        }
        z.last[c] = x[c];
      }
      l = x[0] * outputGain; r = x[1] * outputGain;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
