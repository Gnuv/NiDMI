#pragma once
/* CREATURE (MESURES §423) — Airwindows' Creature (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a chain of up to 33 sine-slew stages: a soft, living distortion — its last knob goes from
 * inverted through dry to wet.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCreature {
  enum { P_DRIVE, P_DEPTH, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float slew[2][102];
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
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    const float source = 1.0f - powf(1.0f - drive, 5.0f);
    int stages = (int)(depth * depth * 32.0f * sqrtf(overallscale)) + 1; if (stages > 101) stages = 101;
    const float wet = inv_wet;                     // upstream: C·2 − 1, its knob 0..1
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = x[c];
        for (int k = 0; k < stages; k++) { x[c] = (z.slew[c][k] + sinf(z.slew[c][k] - x[c]) * 0.5f) * source; z.slew[c][k] = x[c] * 0.5f; }
        if (stages % 2 > 0) x[c] = -x[c];
        x[c] = x[c] * wet + d * dry;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
