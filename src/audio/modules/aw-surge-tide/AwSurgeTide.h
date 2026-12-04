#pragma once
/* SURGETIDE (MESURES §423) — Airwindows' SurgeTide (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a surge suppressor with a slow tide: a level follower of second order that subtracts the swell.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSurgeTide {
  enum { P_NODE, P_RATE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float chaseA, chaseB, chaseC;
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
    const float node = s->p[P_NODE]; (void)node;
    const float rate = s->p[P_RATE]; (void)rate;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float attack = (rate + 0.1f) * 0.0005f / overallscale;
    const float decay = (rate + 0.001f) * 0.00005f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      float il = l * 8.0f * node, ir = r * 8.0f * node;
      float sense = fabsf(il); if (fabsf(ir) > sense) sense = fabsf(ir);
      if (z.chaseC < sense) z.chaseA += attack;
      if (z.chaseC > sense) z.chaseA -= decay;
      if (z.chaseA > decay) z.chaseA = decay; if (z.chaseA < -attack) z.chaseA = -attack;
      z.chaseB += z.chaseA / overallscale;
      if (z.chaseB > decay) z.chaseB = decay; if (z.chaseB < -attack) z.chaseB = -attack;
      z.chaseC += z.chaseB / overallscale;
      if (z.chaseC > 1.0f) z.chaseC = 1.0f; if (z.chaseC < 0.0f) z.chaseC = 0.0f;
      l = dl - il * z.chaseC * node; r = dr - ir * z.chaseC * node;
      l = dl * (1.0f - dry_wet) + l * dry_wet; r = dr * (1.0f - dry_wet) + r * dry_wet;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
