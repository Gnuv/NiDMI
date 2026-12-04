#pragma once
/* CONSOLE7CASCADE (MESURES §426) — Airwindows' Console7Cascade (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Console7Cascade: Console7's Cascade — five Butterworth lowpasses at 20 kHz (a tenth order, the Q falling), a console sine
 * saturation after each, the level glided as upstream.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole7Cascade {
  enum { P_AMOUNT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float k[5][5]; float m[2][5][4]; float gainchase, chasespeed; bool init;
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
  // Console7 Cascade / Crunch: five DF1 Butterworth lowpasses at 20 kHz (a tenth order), a console sine saturation
  // after each, the gain glided towards the control.
  static inline float c7sat(float v) {
    if (v > 1.097f) v = 1.097f;
    if (v < -1.097f) v = -1.097f;
    const float a = fabsf(v);
    return ((sinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.8f) + (sinf(v) * 0.2f);
  }
  static inline float df1(const float* k, float* m, float v) {
    const float o = k[0] * v + k[1] * m[0] + k[2] * m[1] - k[3] * m[2] - k[4] * m[3];
    m[1] = m[0]; m[0] = v; m[3] = m[2]; m[2] = o; return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float amount = s->p[P_AMOUNT]; (void)amount;
    static constexpr float QS[5] = {3.19622661f, 1.10134463f, 0.70710678f, 0.56116312f, 0.50623256f};
    const float inputgain = 1.0f - ((1.0f - amount) * (1.0f - amount));
    if (!z.init) { z.gainchase = inputgain; z.chasespeed = 64.0f; z.init = true; }
    if (z.gainchase != inputgain) z.chasespeed *= 2.0f;
    if (z.chasespeed > (float)frames) z.chasespeed = (float)frames;
    {
      float f = 20000.0f / s->rate; if (f > 0.49f) f = 0.49f;
      const float K = tanf(3.14159265f * f);
      for (int i = 0; i < 5; i++) {
        const float norm = 1.0f / (1.0f + K / QS[i] + K * K);
        z.k[i][0] = K * K * norm; z.k[i][1] = 2.0f * z.k[i][0]; z.k[i][2] = z.k[i][0];
        z.k[i][3] = 2.0f * (K * K - 1.0f) * norm; z.k[i][4] = (1.0f - K / QS[i] + K * K) * norm;
      }
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.chasespeed *= 0.9999f; z.chasespeed -= 0.01f; if (z.chasespeed < 64.0f) z.chasespeed = 64.0f;
      z.gainchase = ((z.gainchase * z.chasespeed) + inputgain) / (z.chasespeed + 1.0f);
      const float cascade = z.gainchase + (z.gainchase * 0.62f);
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        for (int i = 0; i < 5; i++) { v = df1(z.k[i], z.m[c][i], v); v = c7sat(v * cascade); }
        if (cascade > 1.0f) v /= cascade;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
