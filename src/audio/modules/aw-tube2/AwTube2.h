#pragma once
/* TUBE2 (MESURES §426) — Airwindows' Tube2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Tube2: an asymmetric tube saturation — a sharpened soft clip, a power curve whose order the Tube
 * control sets, a slew-dependent squash, averaged at high rates.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTube2 {
  enum { P_INPUT, P_TUBE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pA[2], pC[2], pE[2];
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
    const float tube = s->p[P_TUBE]; (void)tube;
    const int pf = (int)((9.0f * (1.0f - tube)) + 1.0f);
    const float asym = (float)pf, gs = 1.0f / (float)(pf + 1), os = 1.0f + (1.0f / (float)pf);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c];
        if (input < 1.0f) x *= input;
        if (overallscale > 1.9f) { const float st = x; x += z.pA[c]; z.pA[c] = st; x *= 0.5f; }
        x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
        x /= asym;
        float sh = -x; sh = sh > 0.0f ? 1.0f + sqrtf(sh) : 1.0f - sqrtf(-sh);
        x -= x * fabsf(x) * sh * 0.25f;
        x *= asym;
        float fac = x;
        for (int k = 0; k < pf; k++) fac *= x;
        if ((pf % 2 == 1) && (x != 0.0f)) fac = (fac / x) * fabsf(x);
        fac *= gs; x -= fac; x *= os;
        if (overallscale > 1.9f) { const float st = x; x += z.pC[c]; z.pC[c] = st; x *= 0.5f; }
        float slew = z.pE[c] - x;
        if (overallscale > 1.9f) { const float st = x; x += z.pE[c]; z.pE[c] = st; x *= 0.5f; } else z.pE[c] = x;
        slew = slew > 0.0f ? 1.0f + (sqrtf(slew) * 0.5f) : 1.0f - (sqrtf(-slew) * 0.5f);
        x -= x * fabsf(x) * slew * gs;
        x = x > 0.52f ? 0.52f : (x < -0.52f ? -0.52f : x);
        io[c] = x * 1.923076923076923f;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
