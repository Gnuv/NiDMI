#pragma once
/* INTERSTAGE (MESURES §424) — Airwindows' Interstage (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the interstage transformer between two amplifier stages: a soft average, slow lowpasses
 * subtracted, and a slew bound at the golden ratio — a subtle glue.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwInterstage {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2][6], last[2]; bool flip;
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
    z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float firstStage = 0.381966011250105f / overallscale;
    const float iirAmount = 0.00295f / overallscale;
    const float threshold = 0.381966011250105f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = x[c];
        float v = (x[c] + z.last[c]) * 0.5f;
        float* q = z.iir[c] + (z.flip ? 0 : 1);   // A C E on a flip, B D F on the other
        q[0] = q[0] * (1.0f - firstStage) + v * firstStage; v = q[0];
        q[2] = q[2] * (1.0f - iirAmount) + v * iirAmount; v = q[2];
        q[4] = q[4] * (1.0f - iirAmount) + v * iirAmount; v = q[4];
        v = dry - v;
        if (v - q[0] > threshold) v = q[0] + threshold;
        if (v - q[0] < -threshold) v = q[0] - threshold;
        x[c] = v;
      }
      z.flip = !z.flip;
      z.last[0] = x[0]; z.last[1] = x[1];
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
