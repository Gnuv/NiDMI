#pragma once
/* SURGE (MESURES §425) — Airwindows' Surge (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a compressor whose gain reduction is chased through four integrators — a surge that
 * swells and recedes rather than clamping.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSurge {
  enum { P_SURGE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float cA, cB, cC, cD;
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
    const float surge = s->p[P_SURGE]; (void)surge;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float chaseMax = 0.0f;
    const float intensity = (1.0f - (1.0f - surge) * (1.0f - surge)) * 0.7f;
    const float attack = ((intensity + 0.1f) * 0.0005f) / overallscale;
    const float decay = ((intensity + 0.001f) * 0.00005f) / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float xl = l * 8.0f * intensity, xr = r * 8.0f * intensity;
      float sense = fabsf(xl); if (fabsf(xr) > sense) sense = fabsf(xr);
      if (chaseMax < sense) z.cA += attack;
      if (chaseMax > sense) z.cA -= decay;
      if (z.cA > decay) z.cA = decay; if (z.cA < -attack) z.cA = -attack;
      z.cB += z.cA / overallscale; if (z.cB > decay) z.cB = decay; if (z.cB < -attack) z.cB = -attack;
      z.cC += z.cB / overallscale; if (z.cC > decay) z.cC = decay; if (z.cC < -attack) z.cC = -attack;
      z.cD += z.cC / overallscale; if (z.cD > 1.0f) z.cD = 1.0f; if (z.cD < 0.0f) z.cD = 0.0f;
      chaseMax = z.cA; if (chaseMax < z.cB) chaseMax = z.cB; if (chaseMax < z.cC) chaseMax = z.cC; if (chaseMax < z.cD) chaseMax = z.cD;
      xl = dryL - (xl * chaseMax * intensity); xr = dryR - (xr * chaseMax * intensity);
      l = dryL * (1.0f - dry_wet) + xl * dry_wet; r = dryR * (1.0f - dry_wet) + xr * dry_wet;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
