#pragma once
/* CAPACITOR2 (MESURES §424) — Airwindows' Capacitor2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a highpass and a lowpass of one-pole stages taken in turn from a set of six — the « capacitor »
 * whose cutoff bends with the level (non-linearity), its settings chased smoothly.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCapacitor2 {
  enum { P_LOWPASS, P_HIGHPASS, P_NONLIN, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hp[2][6], lp[2][6], lowBase, highBase, wet, lastLow, lastHigh, lastWet; int count;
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
    z.lowBase = 1.0f; z.wet = 1.0f; z.lastLow = z.lastHigh = z.lastWet = 1000.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float lowpass = s->p[P_LOWPASS]; (void)lowpass;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float nonlin = s->p[P_NONLIN]; (void)nonlin;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static constexpr uint8_t kPair[6][2] = {{1, 3}, {2, 4}, {1, 5}, {2, 3}, {1, 4}, {2, 5}};
    const float lowChase = lowpass * lowpass, highChase = highpass * highpass;
    const float nl = 1.0f + (1.0f - nonlin) * 6.0f;
    const float nonLinTrim = 1.5f / powf(nl, 1.0f / 3.0f);
    const float lowSpeed = 300.0f / (fabsf(z.lastLow - lowChase) + 1.0f);
    const float highSpeed = 300.0f / (fabsf(z.lastHigh - highChase) + 1.0f);
    const float wetSpeed = 300.0f / (fabsf(z.lastWet - dry_wet) + 1.0f);
    z.lastLow = lowChase; z.lastHigh = highChase; z.lastWet = dry_wet;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      z.lowBase = (z.lowBase * lowSpeed + lowChase) / (lowSpeed + 1.0f);
      z.highBase = (z.highBase * highSpeed + highChase) / (highSpeed + 1.0f);
      z.wet = (z.wet * wetSpeed + dry_wet) / (wetSpeed + 1.0f);
      z.count++; if (z.count > 5) z.count = 0;
      const uint8_t st[3] = {0, kPair[z.count][0], kPair[z.count][1]};
      for (int c = 0; c < 2; c++) {
        const float diel = fabsf(2.0f - ((x[c] + nl) / nl));
        const float la = z.lowBase * diel, ha = z.highBase * diel;
        float v = x[c];
        for (int k = 0; k < 3; k++) {
          float& h = z.hp[c][st[k]]; h = h * (1.0f - ha) + v * ha; v -= h;
          float& q = z.lp[c][st[k]]; q = q * (1.0f - la) + v * la; v = q;
        }
        x[c] = d[c] * (1.0f - z.wet) + v * nonLinTrim * z.wet;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
