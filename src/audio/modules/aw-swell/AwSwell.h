#pragma once
/* SWELL (MESURES §423) — Airwindows' Swell (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: an auto-swell: a note above the threshold fades in slowly, and fades away when it falls below.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSwell {
  enum { P_THRESH, P_SWELL, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float sw[2]; bool louder[2];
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
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float swell = s->p[P_SWELL]; (void)swell;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float on = thresh * thresh * swell;
    const float speedOn = swell * swell * 0.001f / overallscale;
    const float off = on * swell;
    const float speedOff = sinf(swell) * 0.01f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = x[c];
        if (fabsf(x[c]) > on && !z.louder[c]) z.louder[c] = true;
        if (fabsf(x[c]) < off && z.louder[c]) z.louder[c] = false;
        if (z.louder[c]) z.sw[c] = z.sw[c] * (1.0f - speedOn) + speedOn; else z.sw[c] *= 1.0f - speedOff;
        x[c] *= z.sw[c];
        if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + dry * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
