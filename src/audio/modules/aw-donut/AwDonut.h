#pragma once
/* DONUT (MESURES §424) — Airwindows' Donut (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: an envelope filter: a state-variable lowpass whose cutoff and resonance follow the level
 * through a Bézier-smoothed follower (attack, release), its band folded back by a sine.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDonut {
  enum { P_ATTACK, P_RELEASE, P_BASE_FREQ, P_MOVE_FREQ, P_BASE_RESO, P_MOVE_RESO, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bez[2][5], bezMin[2], low[2], band[2], fs, rs, os; bool primed;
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
    z.bez[0][4] = z.bez[1][4] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float attack = s->p[P_ATTACK]; (void)attack;
    const float release = s->p[P_RELEASE]; (void)release;
    const float base_freq = s->p[P_BASE_FREQ]; (void)base_freq;
    const float move_freq = s->p[P_MOVE_FREQ]; (void)move_freq;
    const float base_reso = s->p[P_BASE_RESO]; (void)base_reso;
    const float move_reso = s->p[P_MOVE_RESO]; (void)move_reso;
    const float output = s->p[P_OUTPUT]; (void)output;
    float bezRez = powf(1.0f - attack, 6.0f) / overallscale, sloRez = powf(1.0f - release, 6.0f) / overallscale;
    bezRez = bezRez < 0.00001f ? 0.00001f : (bezRez > 1.0f ? 1.0f : bezRez);
    sloRez = sloRez < 0.00001f ? 0.00001f : (sloRez > 1.0f ? 1.0f : sloRez);
    const float freq = powf(base_freq, overallscale + 1.0f) * 1.225f;
    float reso = (1.0f - base_reso) * (1.0f - base_reso); if (reso < 0.001f) reso = 0.001f;
    const float movReso = -move_reso;
    const float outT = output / sqrtf(reso);
    if (!z.primed) { z.fs = freq; z.rs = reso; z.os = outT; z.primed = true; }
    const float fMin = 0.004f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.fs += (freq - z.fs) * 0.015625f; z.rs += (reso - z.rs) * 0.015625f; z.os += (outT - z.os) * 0.015625f;
      const float outG = z.os;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* b = z.bez[c];   // A B C Ctrl cycle
        const float ctrl = fabsf(x[c]);
        z.bezMin[c] -= sloRez; if (z.bezMin[c] < ctrl) z.bezMin[c] = ctrl;
        b[4] += bezRez;
        b[3] += z.bezMin[c] * bezRez;
        if (b[4] > 1.0f) { b[4] -= 1.0f; b[2] = b[1]; b[1] = b[0]; b[0] = b[3]; b[3] = 0.0f; }
        const float CB = b[2] * (1.0f - b[4]) + b[1] * b[4];
        const float BA = b[1] * (1.0f - b[4]) + b[0] * b[4];
        const float CBA = (b[1] + CB * (1.0f - b[4]) + BA * b[4]) * 0.5f;
        float mF = z.fs + CBA * move_freq; mF = mF < fMin ? fMin : (mF > 1.225f ? 1.225f : mF);
        float mR = z.rs + CBA * movReso; mR = mR < 0.001f ? 0.001f : (mR > 1.0f ? 1.0f : mR);
        z.low[c] += mF * z.band[c];
        z.band[c] += mF * (mR * x[c] - z.low[c] - mR * z.band[c]);
        x[c] = (z.low[c] - sinf(z.band[c] * 0.5f)) * outG;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
