#pragma once
/* TREMOLO (MESURES §426) — Airwindows' Tremolo (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Tremolo: a tremolo whose dips also thicken the sound — the gain follows a shaped sine, the
 * waveform saturated or thinned with it; speed and depth chased smoothly.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTremolo {
  enum { P_SPEED, P_DEPTH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float sweep, spA, dpA, lastS, lastD;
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
    z.sweep = 1.570796327f; z.spA = 1.0f; z.lastS = z.lastD = 1000.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float spC = powf(speed, 4.0f), dpC = depth;
    const float spS = 300.0f / (fabsf(z.lastS - spC) + 1.0f), dpS = 300.0f / (fabsf(z.lastD - dpC) + 1.0f);
    z.lastS = spC; z.lastD = dpC;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.spA = ((z.spA * spS) + spC) / (spS + 1.0f);
      z.dpA = ((z.dpA * dpS) + dpC) / (dpS + 1.0f);
      const float sp = (0.0001f + (z.spA / 1000.0f)) / overallscale;
      const float dp = 1.0f - powf(1.0f - z.dpA, 5.0f), skew = 1.0f + powf(z.dpA, 9.0f);
      const float dens = ((1.0f - z.dpA) * 2.0f) - 1.0f;
      const float off = sinf(z.sweep);
      z.sweep += sp; if (z.sweep > 3.141592653589793f) z.sweep -= 3.141592653589793f;
      float ctl = fabsf(off);
      if (dens > 0.0f) ctl = (ctl * (1.0f - dens)) + (sinf(ctl) * dens);
      else ctl = (ctl * (1.0f + dens)) + ((1.0f - cosf(ctl)) * -dens);
      const float th = ((ctl * 2.0f) - 1.0f) * skew, thick = fabsf(th);
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c]; float x = d;
        float b = fabsf(x); if (b > 1.57079633f) b = 1.57079633f;
        b = th > 0.0f ? sinf(b) : 1.0f - cosf(b);
        x = x > 0.0f ? (x * (1.0f - thick)) + (b * thick) : (x * (1.0f - thick)) - (b * thick);
        x *= (1.0f - ctl) * 2.0f;
        io[c] = (d * (1.0f - dp)) + (x * dp);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
