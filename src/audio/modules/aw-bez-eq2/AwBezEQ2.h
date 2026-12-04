#pragma once
/* BEZEQ2 (MESURES §426) — Airwindows' BezEQ2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BezEQ2: a three-band EQ split by undersampled Bezier curves, each band delayed to line up with the
 * curve that splits it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBezEQ2 {
  enum { P_TREBLE, P_TREBLE_X, P_MID, P_BASS_X, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pa[2][3], sa[2], pb[2][3], sb[2]; float cycA, cycB; float aL[2][4101], bL[2][4101]; int cA, cB;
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
  static inline float bez3(const float* p, float X) {   // A, B, C
    const float cb = (p[2] * (1.0f - X)) + (p[1] * X), ba = (p[1] * (1.0f - X)) + (p[0] * X);
    return (p[1] + (cb * (1.0f - X)) + (ba * X)) * 0.25f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float treble_x = s->p[P_TREBLE_X]; (void)treble_x;
    const float mid = s->p[P_MID]; (void)mid;
    const float bass_x = s->p[P_BASS_X]; (void)bass_x;
    const float bass = s->p[P_BASS]; (void)bass;
    const float tG = treble * 2.0f, mG = mid * 2.0f, bG = bass * 2.0f;
    float dA = treble_x / overallscale; dA = dA < 0.00001f ? 0.00001f : (dA > 1.0f ? 1.0f : dA);
    int mD = (int)(1.0f / dA); if (mD > 4096) mD = 4096; dA = 1.0f / mD;
    const float mT = 1.0f - (dA * ((float)mD / (mD + 1.0f))); mD = (int)(mD * 0.5f * mT);
    float dB = bass_x * bass_x / overallscale; dB = dB < 0.00001f ? 0.00001f : (dB > 1.0f ? 1.0f : dB);
    int bD = (int)(1.0f / dB); if (bD > 4096) bD = 4096; dB = 1.0f / bD;
    const float bT = 1.0f - (dB * ((float)bD / (bD + 1.0f))); bD = (int)(bD * 0.5f * bT);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      z.cycA += dA; for (int c = 0; c < 2; c++) z.sa[c] += io[c] * dA;
      if (z.cycA > 1.0f) { z.cycA = 0.0f; for (int c = 0; c < 2; c++) { z.pa[c][2] = z.pa[c][1]; z.pa[c][1] = z.pa[c][0]; z.pa[c][0] = z.sa[c]; z.sa[c] = 0.0f; } }
      float m[2], tr[2];
      for (int c = 0; c < 2; c++) m[c] = bez3(z.pa[c], z.cycA * mT);
      for (int c = 0; c < 2; c++) z.aL[c][z.cA] = io[c];
      z.cA++; if (z.cA < 0 || z.cA > mD) z.cA = 0;
      for (int c = 0; c < 2; c++) { io[c] = z.aL[c][z.cA - (z.cA > mD ? mD + 1 : 0)]; tr[c] = io[c] - m[c]; }
      z.cycB += dB; for (int c = 0; c < 2; c++) z.sb[c] += m[c] * dB;
      if (z.cycB > 1.0f) { z.cycB = 0.0f; for (int c = 0; c < 2; c++) { z.pb[c][2] = z.pb[c][1]; z.pb[c][1] = z.pb[c][0]; z.pb[c][0] = z.sb[c]; z.sb[c] = 0.0f; } }
      float b[2];
      for (int c = 0; c < 2; c++) { b[c] = bez3(z.pb[c], z.cycB * bT); if (mG > 0.0001f) m[c] += tr[c] * (tG / mG); z.bL[c][z.cB] = m[c]; }
      z.cB++; if (z.cB < 0 || z.cB > bD) z.cB = 0;
      for (int c = 0; c < 2; c++) { m[c] = z.bL[c][z.cB - (z.cB > bD ? bD + 1 : 0)] - b[c]; io[c] = (b[c] * bG) + (m[c] * mG); }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
