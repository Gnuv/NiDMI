#pragma once
/* WEAVE (MESURES §426) — Airwindows' Weave (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Weave: the Spiral saturation woven with a square root (x·√|x| into the sine series), between an input and
 * an output glided by Bezier curves, its edges eased by derivatives (BIP).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwWeave {
  enum { P_INPUT, P_SMOOTH, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bz[8]; float cyc; float bip[2][8];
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
    const float input = s->p[P_INPUT]; (void)input;
    const float smooth = s->p[P_SMOOTH]; (void)smooth;
    const float output = s->p[P_OUTPUT]; (void)output;
    float rez = powf((1.0f - smooth) * 0.25f, 3.0f) / overallscale; if (rez < 0.00001f) rez = 0.00001f;
    int stepped = 999999; if (rez > 0.000001f) stepped = (int)(1.0f / rez);
    rez = 0.99999999f / stepped;
    const float trimB = 1.0f - (rez * ((float)stepped / (stepped + 1.0f)));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.cyc += rez;
      if (z.cyc > trimB) { z.cyc = 0.0f;
        z.bz[2] = z.bz[1]; z.bz[1] = z.bz[0]; z.bz[6] = z.bz[5]; z.bz[5] = z.bz[4];
        z.bz[0] = input * 10.0f; z.bz[4] = output; }
      const float lp = z.cyc;
      const float gIn = (z.bz[1] + (z.bz[2] * (1.0f - lp) * (1.0f - lp)) + (z.bz[1] * 2.0f * (1.0f - lp) * lp) + (z.bz[0] * lp * lp)) * 0.5f;
      const float gOut = (z.bz[5] + (z.bz[6] * (1.0f - lp) * (1.0f - lp)) + (z.bz[5] * 2.0f * (1.0f - lp) * lp) + (z.bz[4] * lp * lp)) * 0.5f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c] * gIn;
        const float delta = x;
        if (x != 0.0f) {
          x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
          x *= 1.27f;
          const float wv = sqrtf(fabsf(x));
          float sp = x * wv; const float X = sp * sp; float t = sp * X;
          sp -= t * 0.16666666666666666f; t *= X;
          sp += t * 0.00833333333333333f; t *= X;
          sp -= t * 0.00019841269841269f; t *= X;
          sp += t * 0.00000275573192239f; t *= X;
          sp -= t * 0.00000002505210838f; t *= X;
          sp += t * 0.00000000016059043f;
          x = sp / wv;
        }
        float* b = z.bip[c];
        b[0] = delta - x;
        b[1] = b[4] - b[0]; b[4] = b[0];
        b[2] = b[5] - b[1]; b[5] = b[1];
        b[3] = b[6] - b[2]; b[6] = b[2];
        const float dvE = b[7] - b[3]; b[7] = b[3];
        x *= (1.0f + (fabsf(b[2]) * 0.0618f) + (fabsf(b[3]) * -0.05982f) + (fabsf(dvE) * 0.0206f));
        io[c] = x * gOut;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
