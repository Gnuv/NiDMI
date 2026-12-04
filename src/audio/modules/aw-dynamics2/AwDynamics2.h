#pragma once
/* DYNAMICS2 (MESURES §426) — Airwindows' Dynamics2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Dynamics2: a compressor whose fast and slow envelopes are undersampled Bezier curves, faded into one
 * another, and a gate that opens on peaks.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDynamics2 {
  enum { P_THRESH, P_ATTACK, P_RELEASE, P_GATE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float fA[2][3], fS[2][3], sF[2], sS[2]; float cycF, cycS, maxF, bGate;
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
    z.cycF = z.cycS = 1.0f; z.bGate = 2.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float bezC(const float* p, float c) {   // p: A, B, C
    const float cb = (p[2] * (1.0f - c)) + (p[1] * c), ba = (p[1] * (1.0f - c)) + (p[0] * c);
    return (p[1] + (cb * (1.0f - c)) + (ba * c)) * 0.5f;
  }
  static inline float fmx(float a, float b) { return a > b ? a : b; }
  static inline float fmn(float a, float b) { return a < b ? a : b; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float attack = s->p[P_ATTACK]; (void)attack;
    const float release = s->p[P_RELEASE]; (void)release;
    const float gate = s->p[P_GATE]; (void)gate;
    const float th = powf(1.0f - thresh, 6.0f) * 8.0f;
    float rez = powf(1.0f - attack, 8.0f) / overallscale;
    float slo = powf(1.0f - release, 12.0f) / overallscale;
    slo = fmn(fmx(slo - (rez * 0.5f), 0.00001f), 1.0f);
    rez = fmn(fmx(rez, 0.0001f), 1.0f);
    const float gt = powf(powf(gate, 4.0f), sqrtf(th + 1.0f));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      if (fmx(fabsf(l), fabsf(r)) > gt + (slo * z.bGate)) z.bGate = ((z.bGate * overallscale * 3.0f) + 3.0f) * (0.25f / overallscale);
      else z.bGate = fmx(0.0f, z.bGate - (slo * slo));
      if (th > 0.0f) { io[0] *= (th * 0.5f) + 1.0f; io[1] *= (th * 0.5f) + 1.0f; }
      z.cycF += rez;
      for (int c = 0; c < 2; c++) z.sF[c] += fabsf(io[c]) * rez;
      z.maxF = fmx(z.maxF, fmx(fabsf(io[0]), fabsf(io[1])));
      if (z.cycF > 1.0f) {
        z.cycF -= 1.0f;
        for (int c = 0; c < 2; c++) {
          if (z.maxF < gt) z.sF[c] = z.maxF / gt;
          if (z.sF[c] < gt) z.sF[c] = 0.0f;
          z.fA[c][2] = z.fA[c][1]; z.fA[c][1] = z.fA[c][0]; z.fA[c][0] = z.sF[c]; z.sF[c] = 0.0f;
        }
        z.maxF = 0.0f;
      }
      z.cycS += slo;
      for (int c = 0; c < 2; c++) z.sS[c] += fabsf(io[c]) * slo;
      if (z.cycS > 1.0f) {
        z.cycS -= 1.0f;
        for (int c = 0; c < 2; c++) {
          if (z.sS[c] < gt) z.sS[c] = 0.0f;
          z.fS[c][2] = z.fS[c][1]; z.fS[c][1] = z.fS[c][0]; z.fS[c][0] = z.sS[c]; z.sS[c] = 0.0f;
        }
      }
      for (int c = 0; c < 2; c++) {
        const float F = bezC(z.fA[c], z.cycF), S = bezC(z.fS[c], z.cycS);
        float mx = fmx(S, F); if (mx > 0.0f) mx = 1.0f / mx;
        const float fade = ((S * -mx) + (F * mx) + 1.0f) * 0.5f;
        if (th > 0.0f) io[c] *= 1.0f - fmn(((S * (1.0f - fade)) + (F * fade)) * th, 1.0f);
      }
      if (z.bGate < 1.0f && gt > 0.0f) { io[0] *= z.bGate; io[1] *= z.bGate; }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
