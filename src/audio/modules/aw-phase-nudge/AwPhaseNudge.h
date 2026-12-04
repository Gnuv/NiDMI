#pragma once
/* PHASENUDGE (MESURES §426) — Airwindows' PhaseNudge (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a golden-ratio allpass of up to 1500 samples between a soft saturation and its undoing — the
 * phase nudged, the sound loosened.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPhaseNudge {
  enum { P_NUDGE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dL[1503], dR[1503]; int one, maxdelay;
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
    z.one = 1; z.maxdelay = 9001;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float pnIn(float x) { x /= 4.0f; const float b = sinf(fabsf(x)); return x > 0.0f ? b : -b; }
  static inline float pnOut(float x) { const float b = 1.0f - cosf(fabsf(x)); return (x > 0.0f ? x - b : x + b) * 4.0f; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float nudge = s->p[P_NUDGE]; (void)nudge;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float outAll = 0.618033988749894848204586f;
    const int target = (int)(nudge * nudge * nudge * 1501.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      l = pnIn(l); r = pnIn(r);
      if (abs(z.maxdelay - target) > 1500) z.maxdelay = target;
      if (z.maxdelay < target) { z.maxdelay++; z.dL[z.maxdelay] = (z.dL[0] + z.dL[z.maxdelay - 1]) / 2.0f; z.dR[z.maxdelay] = (z.dR[0] + z.dR[z.maxdelay - 1]) / 2.0f; }
      if (z.maxdelay > target) { z.maxdelay--; z.dL[z.maxdelay] = (z.dL[0] + z.dL[z.maxdelay]) / 2.0f; z.dR[z.maxdelay] = (z.dR[0] + z.dR[z.maxdelay]) / 2.0f; }
      int ap = z.one - 1; if (ap < 0 || ap > z.maxdelay) ap = z.maxdelay;
      l -= z.dL[ap] * outAll; r -= z.dR[ap] * outAll;
      if (z.one < 0 || z.one > 1502) z.one = 0;
      z.dL[z.one] = l; z.dR[z.one] = r;
      l *= outAll; r *= outAll;
      z.one--; if (z.one < 0 || z.one > z.maxdelay) z.one = z.maxdelay;
      l += z.dL[z.one]; r += z.dR[z.one];
      l = pnOut(l); r = pnOut(r);
      if (dry_wet < 1.0f) { l = dryL * (1.0f - dry_wet) + l * dry_wet; r = dryR * (1.0f - dry_wet) + r * dry_wet; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
