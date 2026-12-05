#pragma once
/* SUBSONLY (MESURES §426) — Airwindows' SubsOnly (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: SubsOnly: only the subs — 26 one-pole lowpasses at a fixed corner, a gain that decays from 1.42 towards 1 between
 * them and a hard clamp after each, to hear what lives below the bass. No control upstream: a Mélange added.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSubsOnly {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lp[2][26];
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
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float iirAmount = (2250.0f / 44100.0f) / overallscale, alt = 1.0f - iirAmount;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float g = 1.42f, v = io[c];
        v *= g; g = ((g - 1.0f) * 0.75f) + 1.0f;
        for (int i = 0; i < 26; i++) {
          z.lp[c][i] = (z.lp[c][i] * alt) + (v * iirAmount); v = z.lp[c][i];
          if (i < 25) { v *= g; g = ((g - 1.0f) * 0.75f) + 1.0f; }
          if (v > 1.0f) v = 1.0f;
          if (v < -1.0f) v = -1.0f;
        }
        io[c] = (v * dry_wet) + (io[c] * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
