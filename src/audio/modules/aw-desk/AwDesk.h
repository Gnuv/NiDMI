#pragma once
/* DESK (MESURES §425) — Airwindows' Desk (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the sound of an analog desk: the slope through a sine, a whisper of the last output, a
 * saturation — no control, as the desk had none.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDesk {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], lastOut[2], lastSlew[2];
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
  static inline float dskSin(float v) { const float b = fabsf(v); return b > 1.57079633f ? 1.0f : sinf(b); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float gain = 0.135f, slewgain = 0.208f * overallscale, prevslew = 0.333f * overallscale;
    const float balanceB = 0.0001f / overallscale, balanceA = 1.0f - balanceB;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float slew = x[c] - z.last[c];
        z.last[c] = x[c];
        const float b = dskSin(slew * slewgain);
        slew = slew > 0.0f ? b / slewgain : -(b / slewgain);
        x[c] = (z.lastOut[c] * balanceA) + (z.last[c] * balanceB) + slew;
        z.lastOut[c] = x[c];
        float comb = fabsf(d[c] * z.last[c]); if (comb > 1.0f) comb = 1.0f;
        x[c] -= z.lastSlew[c] * comb * prevslew;
        z.lastSlew[c] = slew;
        x[c] *= gain;
        const float s2 = dskSin(x[c]);
        x[c] = (x[c] > 0.0f ? s2 : -s2) / gain;
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
