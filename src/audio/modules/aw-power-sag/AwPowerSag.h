#pragma once
/* POWERSAG (MESURES §425) — Airwindows' PowerSag (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the sag of a power supply: a running average of the level thickens the sound through a sine
 * or thins it through a cosine, and clamps it when it is too much.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPowerSag {
  enum { P_DEPTH, P_SPEED, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dL[9000], dR[9000], ctl[2]; int gc;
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
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float intensity = powf(depth, 5.0f) * 80.0f;
    const int offsetA = (int)(speed * speed * 3900.0f) + 1;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gc < 0 || z.gc > 4000) z.gc = 4000;
      float x[2] = {l, r}; float* d[2] = {z.dL, z.dR};
      for (int c = 0; c < 2; c++) {
        d[c][z.gc + 4000] = d[c][z.gc] = fabsf(x[c]) * intensity;
        z.ctl[c] += d[c][z.gc] / offsetA;
        z.ctl[c] -= d[c][z.gc + offsetA] / offsetA;
        z.ctl[c] -= 0.000001f;
        float clamp = 1.0f;
        if (z.ctl[c] < 0.0f) z.ctl[c] = 0.0f;
        if (z.ctl[c] > 1.0f) { clamp -= (z.ctl[c] - 1.0f); z.ctl[c] = 1.0f; }
        if (clamp < 0.5f) clamp = 0.5f;
        const float thick = ((1.0f - z.ctl[c]) * 2.0f) - 1.0f, out = fabsf(thick);
        float b = fabsf(x[c]); if (b > 1.57079633f) b = 1.57079633f;
        b = thick > 0.0f ? sinf(b) : 1.0f - cosf(b);
        x[c] = x[c] > 0.0f ? x[c] * (1.0f - out) + b * out : x[c] * (1.0f - out) - b * out;
        x[c] *= clamp;
      }
      z.gc--;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
