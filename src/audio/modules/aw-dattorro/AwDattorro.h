#pragma once
/* DATTORRO (MESURES §420) — Airwindows' Dattorro (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a resonant low-pass after Jon Dattorro’s state-variable filter, its band output folded back
 * through a sine — it sings, and at full resonance rings like a tone.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDattorro {
  enum { P_FREQ, P_RESO, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float low[2], band[2]; float freqA, freqB, resoA, resoB, outA, outB;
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
    z.freqA = z.freqB = 0.5f; z.resoA = z.resoB = 0.5f; z.outA = z.outB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float reso = s->p[P_RESO]; (void)reso;
    const float output = s->p[P_OUTPUT]; (void)output;
    z.freqA = z.freqB; z.resoA = z.resoB; z.outA = z.outB;
    z.freqB = powf(freq, overallscale + 1.0f) * 1.225f;
    z.resoB = (1.0f - reso) * (1.0f - reso);
    if (z.resoB < 0.001f) z.resoB = 0.001f;
    z.outB = output / sqrtf(z.resoB);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)(frames - 1 - i) / (float)frames;
      const float f = z.freqA * t + z.freqB * (1.0f - t);
      const float q = z.resoA * t + z.resoB * (1.0f - t);
      const float o = z.outA * t + z.outB * (1.0f - t);
      z.low[0] += f * z.band[0]; z.band[0] += f * (q * l - z.low[0] - q * z.band[0]);
      l = (z.low[0] - sinf(z.band[0] * 0.5f)) * o;
      z.low[1] += f * z.band[1]; z.band[1] += f * (q * r - z.low[1] - q * z.band[1]);
      r = (z.low[1] - sinf(z.band[1] * 0.5f)) * o;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
