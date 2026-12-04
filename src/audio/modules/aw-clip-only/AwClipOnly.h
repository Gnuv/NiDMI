#pragma once
/* CLIPONLY (MESURES §426) — Airwindows' ClipOnly (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the first ClipOnly: nothing until the signal goes over −0.2 dB, then only the samples around the
 * over softened — one sample of latency.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwClipOnly {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2]; bool pos[2], neg[2];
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
  static inline float co1(float x, float& last, bool& pos, bool& neg) {
    const float h = 0.7390851332151606f, sf = 1.0f - h, rc = 0.9549925859f;
    if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
    if (pos) { if (x < last) last = (rc * h) + (x * sf); else last = (last * h) + (rc * sf); }
    pos = false;
    if (x > rc) { pos = true; x = (rc * h) + (last * sf); }
    if (neg) { if (x > last) last = (-rc * h) + (x * sf); else last = (last * h) + (-rc * sf); }
    neg = false;
    if (x < -rc) { neg = true; x = (-rc * h) + (last * sf); }
    const float y = last;
    last = x;
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;

    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      l = co1(l, z.last[0], z.pos[0], z.neg[0]); r = co1(r, z.last[1], z.pos[1], z.neg[1]);
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
