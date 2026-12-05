#pragma once
/* PUNCHYDELUXE (MESURES §426) — Airwindows' PunchyDeluxe (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PunchyDeluxe: a saturation voiced in twelve golden-ratio bands — ten weights, Hell to Rarely, from the top
 * down — repeated over 11 to 15 driven poles, each with a sine clip whose derivatives shape the attack; the
 * weakest weight pads the result before a last clip.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPunchyDeluxe {
  enum { P_HELL, P_FIZZ, P_PICK, P_SATAN, P_DANGER, P_CRITICAL, P_H_MEAT, P_L_MEAT, P_SWING, P_RARELY, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float angS[2][16][12], angA[2][16][12]; float bip[2][16][8]; float bop[2][8];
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
  static inline float pdxClip(float v, float* d) {
    // a sine soft clip, then the clipped part's derivatives (velocity, acceleration, jerk, snap) shape the gain
    const float delta = v;
    if (v > 1.5707963f) v = 1.5707963f; if (v < -1.5707963f) v = -1.5707963f;
    v = sinf(v);
    d[0] = delta - v;
    d[1] = d[4] - d[0]; d[4] = d[0];
    d[2] = d[5] - d[1]; d[5] = d[1];
    d[3] = d[6] - d[2]; d[6] = d[2];
    const float e = d[7] - d[3]; d[7] = d[3];
    return v * (1.0f + (fabsf(d[2]) * 0.0618f) - (fabsf(d[3]) * 0.05982f) + (fabsf(e) * 0.0206f));
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float hell = s->p[P_HELL]; (void)hell;
    const float fizz = s->p[P_FIZZ]; (void)fizz;
    const float pick = s->p[P_PICK]; (void)pick;
    const float satan = s->p[P_SATAN]; (void)satan;
    const float danger = s->p[P_DANGER]; (void)danger;
    const float critical = s->p[P_CRITICAL]; (void)critical;
    const float h_meat = s->p[P_H_MEAT]; (void)h_meat;
    const float l_meat = s->p[P_L_MEAT]; (void)l_meat;
    const float swing = s->p[P_SWING]; (void)swing;
    const float rarely = s->p[P_RARELY]; (void)rarely;
    float g[12];
    const float in10[10] = {hell, fizz, pick, satan, danger, critical, h_meat, l_meat, swing, rarely};
    float drive = 1.0f, pad = 1.0f;
    for (int k = 0; k < 10; k++) {
      g[k + 1] = sqrtf(in10[k] * 2.0f);
      if (pad > g[k + 1]) pad = g[k + 1];
      if (drive < g[k + 1]) drive = g[k + 1];
    }
    g[0] = (1.0f + g[1]) * 0.5f; if (g[0] > g[1]) g[0] = g[1];
    g[11] = 1.0f;
    pad = sqrtf(pad);
    int poles = (int)(drive * 11.0f); if (poles > 16) poles = 16;
    const float tune = 0.618f + (overallscale * 0.0055f);
    const float fr0 = (0.92f / overallscale) + (overallscale * 0.01f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        for (int x = 0; x < poles; x++) {
          float fr = fr0;
          float band = v; v = 0.0f;
          float* S = z.angS[c][x]; float* A = z.angA[c][x];
          for (int y = 0; y < 12; y++) {
            A[y] = (A[y] * (1.0f - fr)) + ((band - S[y]) * fr);
            const float q = (S[y] + (A[y] * fr)) * (1.0f - fr);
            const float temp = band;
            band = q + (band * fr);
            S[y] = q + (band * fr);
            v += (temp - band) * g[y];
            fr *= tune;
          }
          v += band;
          v *= drive;
          v = pdxClip(v, z.bip[c][x]);
        }
        if (pad < 1.0f) v *= pad;
        io[c] = pdxClip(v, z.bop[c]);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
