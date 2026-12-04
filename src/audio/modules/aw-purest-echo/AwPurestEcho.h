#pragma once
/* PURESTECHO (MESURES §426) — Airwindows' PurestEcho (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PurestEcho: an echo of four taps at a quarter, half, three quarters and the whole of its time,
 * each at its level — no feedback, nothing but the taps.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestEcho {
  enum { P_TIME, P_TAP1, P_TAP2, P_TAP3, P_TAP4, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dl[2][32768]; int gcount;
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
    const float time = s->p[P_TIME]; (void)time;
    const float tap1 = s->p[P_TAP1]; (void)tap1;
    const float tap2 = s->p[P_TAP2]; (void)tap2;
    const float tap3 = s->p[P_TAP3]; (void)tap3;
    const float tap4 = s->p[P_TAP4]; (void)tap4;
    const int lim = (int)(65535 * 0.499f);
    const float tm = time * time * 0.999f;
    const float gT = 1.0f / (1.0f + tap1 + tap2 + tap3 + tap4), tT = gT * 0.5f;
    const float tap[4] = {tap1, tap2, tap3, tap4};
    int pos[4], bef[4], aft[4]; float vb[4], va[4];
    for (int k = 0; k < 4; k++) {
      const float at = lim * tm * 0.25f * (k + 1);
      pos[k] = (int)at; const float frac = at - pos[k];
      vb[k] = (1.0f - frac) * tap[k]; va[k] = frac * tap[k];
      bef[k] = pos[k] - 1 < 0 ? 0 : pos[k] - 1; aft[k] = pos[k] + 1;
    }
    const int N = lim;   // upstream mirrors each write lim samples on
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gcount < 0 || z.gcount > lim) z.gcount = lim;
      const int g = z.gcount;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* b = z.dl[c]; b[g] = io[c] * tT;
        float acc = 0.0f;
        for (int k = 3; k >= 0; k--) {
          int i = g + bef[k]; acc += b[i >= N ? i - N : i] * vb[k];
          i = g + aft[k]; acc += b[i >= N ? i - N : i] * va[k];
        }
        for (int k = 3; k >= 0; k--) { const int i = g + pos[k]; acc += b[i >= N ? i - N : i] * tap[k]; }
        io[c] = (io[c] * gT) + acc;
      }
      z.gcount--;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
