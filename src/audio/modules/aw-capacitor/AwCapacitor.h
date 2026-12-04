#pragma once
/* CAPACITOR (MESURES §426) — Airwindows' Capacitor (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Capacitor: a one-pole highpass and lowpass, three of each in series, the second and third of six filters taking turns
 * (a pattern of six samples: the « capacitors »); the controls chase their settings.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCapacitor {
  enum { P_LOWPASS, P_HIGHPASS, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hp[2][6], lp[2][6]; float lA, hA, wA, lastL, lastH, lastW; int cnt; bool init;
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
  static inline float capStage(float v, float* hp, float* lp, int k, float hA, float ihA, float lA, float ilA) {
    hp[k] = (hp[k] * ihA) + (v * hA); v -= hp[k];
    lp[k] = (lp[k] * ilA) + (v * lA); return lp[k];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float lowpass = s->p[P_LOWPASS]; (void)lowpass;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float lC = lowpass * lowpass, hC = highpass * highpass, wC = dry_wet;
    if (!z.init) { z.lA = 1.0f; z.hA = 0.0f; z.wA = 1.0f; z.lastL = z.lastH = z.lastW = 1000.0f; z.init = true; }
    const float lS = 300.0f / (fabsf(z.lastL - lC) + 1.0f), hS = 300.0f / (fabsf(z.lastH - hC) + 1.0f), wS = 300.0f / (fabsf(z.lastW - wC) + 1.0f);
    z.lastL = lC; z.lastH = hC; z.lastW = wC;
    static constexpr int PAT[6][2] = {{1, 3}, {2, 4}, {1, 5}, {2, 3}, {1, 4}, {2, 5}};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.lA = ((z.lA * lS) + lC) / (lS + 1.0f); const float ilA = 1.0f - z.lA;
      z.hA = ((z.hA * hS) + hC) / (hS + 1.0f); const float ihA = 1.0f - z.hA;
      z.wA = ((z.wA * wS) + wC) / (wS + 1.0f); const float dry = 1.0f - z.wA;
      z.cnt++; if (z.cnt > 5) z.cnt = 0;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        v = capStage(v, z.hp[c], z.lp[c], 0, z.hA, ihA, z.lA, ilA);
        v = capStage(v, z.hp[c], z.lp[c], PAT[z.cnt][0], z.hA, ihA, z.lA, ilA);
        v = capStage(v, z.hp[c], z.lp[c], PAT[z.cnt][1], z.hA, ihA, z.lA, ilA);
        io[c] = (io[c] * dry) + (v * z.wA);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
