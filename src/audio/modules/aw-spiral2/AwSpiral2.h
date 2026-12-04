#pragma once
/* SPIRAL2 (MESURES §424) — Airwindows' Spiral2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Spiral’s smooth sine saturation — sin(x·|x|)/|x| — with a gain, a highpass before it and a
 * « presence » that saturates against the previous sample.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSpiral2 {
  enum { P_INPUT, P_HIGHPASS, P_PRESENCE, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iirA[2], iirB[2], prev[2]; bool flip;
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
    const float input = s->p[P_INPUT]; (void)input;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float presence = s->p[P_PRESENCE]; (void)presence;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float g = (input * 2.0f) * (input * 2.0f);
    const float iirAmount = highpass * highpass * highpass / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        if (g != 1.0f) { x[c] *= g; z.prev[c] *= g; }
        if (z.flip) { z.iirA[c] = z.iirA[c] * (1.0f - iirAmount) + x[c] * iirAmount; x[c] -= z.iirA[c]; }
        else { z.iirB[c] = z.iirB[c] * (1.0f - iirAmount) + x[c] * iirAmount; x[c] -= z.iirB[c]; }
        const float ap = fabsf(z.prev[c]);
        float pres = sinf(x[c] * ap) / (z.prev[c] == 0.0f ? 1.0f : ap);
        const float ax = fabsf(x[c]);
        x[c] = sinf(x[c] * ax) / (ax == 0.0f ? 1.0f : ax);
        if (output < 1.0f) { x[c] *= output; pres *= output; }
        if (presence > 0.0f) x[c] = x[c] * (1.0f - presence) + pres * presence;
        if (dry_wet < 1.0f) x[c] = d[c] * (1.0f - dry_wet) + x[c] * dry_wet;
        z.prev[c] = d[c];
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
