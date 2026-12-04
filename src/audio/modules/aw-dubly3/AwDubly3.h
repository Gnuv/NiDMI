#pragma once
/* DUBLY3 (MESURES §426) — Airwindows' Dubly3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Dubly3: a Dolby-like encode, a sine saturation, then the decode — its tilt from more Dubly to
 * its inverse, its shape the split between the two filters.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubly3 {
  enum { P_INPUT, P_TILT, P_SHAPE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iirE[2], iirD[2], compE[2], compD[2], avgE[2], avgD[2];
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
    z.compE[0] = z.compE[1] = z.compD[0] = z.compD[1] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float dublyStage(float x, float f, float k1, float k2, float amt, float& iir, float& avg, float& comp) {
    iir = (iir * (1.0f - f)) + (x * f);
    float hp = (x - iir) * k1;
    hp += avg; avg = (x - iir) * k2;
    hp = hp > 1.0f ? 1.0f : (hp < -1.0f ? -1.0f : hp);
    float d = fabsf(hp);
    if (d > 0.0f) {
      const float adj = logf(1.0f + (255.0f * d)) / 2.40823996531f;
      if (adj > 0.0f) d /= adj;
      comp = (comp * (1.0f - f)) + (d * f);
      x += (hp * comp) * amt;
    }
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float tilt = s->p[P_TILT]; (void)tilt;
    const float shape = s->p[P_SHAPE]; (void)shape;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float inGain = powf(input * 2.0f, 2.0f), dubAmt = tilt * 2.0f;
    float outAmt = (1.0f - tilt) * -2.0f; if (outAmt < -1.0f) outAmt = -1.0f;
    const float fE = (1.0f - shape) / overallscale, fD = shape / overallscale, outGain = output * 2.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c] * inGain;
        x = dublyStage(x, fE, 2.848f, 1.152f, dubAmt, z.iirE[c], z.avgE[c], z.compE[c]);
        x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);
        x = sinf(x);
        x = dublyStage(x, fD, 2.628f, 1.372f, outAmt, z.iirD[c], z.avgD[c], z.compD[c]);
        io[c] = x * outGain;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
