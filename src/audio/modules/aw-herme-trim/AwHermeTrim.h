#pragma once
/* HERMETRIM (MESURES §423) — Airwindows' HermeTrim (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: EveryTrim for fine work: left, right, mid, side and master, ±1.5 dB each.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHermeTrim {
  enum { P_LEFT, P_RIGHT, P_MID, P_SIDE, P_MASTER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
    const float left = s->p[P_LEFT]; (void)left;
    const float right = s->p[P_RIGHT]; (void)right;
    const float mid = s->p[P_MID]; (void)mid;
    const float side = s->p[P_SIDE]; (void)side;
    const float master = s->p[P_MASTER]; (void)master;
    const float mg = powf(10.0f, master / 20.0f) * 0.5f;
    const float lg = powf(10.0f, left / 20.0f) * mg, rg = powf(10.0f, right / 20.0f) * mg;
    const float midg = powf(10.0f, mid / 20.0f), sideg = powf(10.0f, side / 20.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float m = (l + r) * midg, sd = (l - r) * sideg;
      l = (m + sd) * lg; r = (m - sd) * rg;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
