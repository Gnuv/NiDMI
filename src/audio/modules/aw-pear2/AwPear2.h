#pragma once
/* PEAR2 (MESURES §424) — Airwindows' Pear2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a « pear » filter: up to sixteen one-pole-and-slew stages whose cutoff bends with the signal
 * (non-linear), and an inverse that makes it a highpass.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPear2 {
  enum { P_FREQ, P_NONLIN, P_POLES, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pear[64];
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
    const float freq = s->p[P_FREQ]; (void)freq;
    const float nonlin = s->p[P_NONLIN]; (void)nonlin;
    const float poles = s->p[P_POLES]; (void)poles;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    float fr = freq * freq; if (fr < 0.0001f) fr = 0.0001f;
    const float nl = nonlin * nonlin;
    const float maxPoles = poles * poles * poles * 64.0f;
    const float wet = inv_wet;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      for (int x = 0; x < maxPoles; x += 4) {
        float di = fabsf(fr * (1.0f + l * nl)); if (di > 1.0f) di = 1.0f;
        float slew = ((l - z.pear[x]) + z.pear[x + 1]) * di * 0.5f;
        z.pear[x] = l = di * l + (1.0f - di) * (z.pear[x] + z.pear[x + 1]);
        z.pear[x + 1] = slew;
        di = fabsf(fr * (1.0f + r * nl)); if (di > 1.0f) di = 1.0f;
        slew = ((r - z.pear[x + 2]) + z.pear[x + 3]) * di * 0.5f;
        z.pear[x + 2] = r = di * r + (1.0f - di) * (z.pear[x + 2] + z.pear[x + 3]);
        z.pear[x + 3] = slew;
      }
      l = l * wet + dryL * dry; r = r * wet + dryR * dry;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
