#pragma once
/* PEAR (MESURES §425) — Airwindows' Pear (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a lowpass of up to ten « pear » poles — each a one-pole that also follows the slope — at a
 * cutoff set in octaves; inverted, a highpass.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPear {
  enum { P_BIT_FREQ, P_POLES, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pear[2][20];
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
    const float bit_freq = s->p[P_BIT_FREQ]; (void)bit_freq;
    const float poles = s->p[P_POLES]; (void)poles;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 3) cycleEnd = 3; cycleEnd--;
    const int shift = (int)(10.0f - (bit_freq * 10.0f)) + cycleEnd;
    const float freq = (shift >= 0 && shift <= 16) ? 1.0f / (float)(1 << shift) : 1.0f;
    const float maxPoles = poles * 40.0f;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        for (int k = 0; k < maxPoles; k += 4) {
          float* p = &z.pear[c][k / 2];
          const float slew = ((x[c] - p[0]) + p[1]) * freq * 0.5f;
          p[0] = x[c] = (freq * x[c]) + ((1.0f - freq) * (p[0] + p[1]));
          p[1] = slew;
        }
        x[c] = x[c] * inv_wet + d[c] * dry;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
