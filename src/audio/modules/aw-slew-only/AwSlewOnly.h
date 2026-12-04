#pragma once
/* SLEWONLY (MESURES §426) — Airwindows' SlewOnly (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: SlewOnly: only the slew of the sound, the difference from one sample to the next — what Slew takes away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSlewOnly {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2];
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

    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float d0 = l, d1 = r;
      float o0 = (l - z.last[0]) * 2.302585092994045684f, o1 = (r - z.last[1]) * 2.302585092994045684f;
      z.last[0] = l; z.last[1] = r;
      o0 = o0 > 1.0f ? 1.0f : (o0 < -1.0f ? -1.0f : o0);
      o1 = o1 > 1.0f ? 1.0f : (o1 < -1.0f ? -1.0f : o1);
      l = (d0 * (1.0f - dry_wet)) + (o0 * dry_wet); r = (d1 * (1.0f - dry_wet)) + (o1 * dry_wet);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
