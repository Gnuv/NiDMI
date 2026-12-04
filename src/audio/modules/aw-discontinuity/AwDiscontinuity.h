#pragma once
/* DISCONTINUITY (MESURES §424) — Airwindows' Discontinuity (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the distortion of air itself at very loud levels: three short delays whose length follows the
 * waveform (a loud wave travels at its own speed) — set the dB that full scale stands for.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDiscontinuity {
  enum { P_TOP_DB, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[2][3][95]; float pos[2][3]; int at[2][3]; float lastTop;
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
    for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) z.at[c][k] = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float top_db = s->p[P_TOP_DB]; (void)top_db;
    const int N = 90;
    const float topdB = 0.000000075f * powf(10.0f, top_db / 20.0f) * overallscale;
    if (z.lastTop != topdB) {
      if (z.lastTop > 0.0f) {
        const float k = topdB / z.lastTop;
        for (int c = 0; c < 2; c++) for (int j = 0; j < 3; j++) for (int i = 0; i < N; i++) {
          float v = z.buf[c][j][i] * k; z.buf[c][j][i] = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
        }
      }
      z.lastTop = topdB;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c] * topdB;
        v = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
        for (int k = 0; k < 3; k++) {
          float* b = z.buf[c][k]; int& at = z.at[c][k]; float& p = z.pos[c][k];
          b[at] = v; p *= 0.5f; p += fabsf((v * ((v * 0.25f) - 0.5f)) * 0.5f);
          int dly = (int)floorf(p * (float)N);
          const float fr = p * (float)N - (float)dly;
          int i0 = at - dly; if (i0 < 0) i0 += N;
          int i1 = at - dly - 1; if (i1 < 0) i1 += N;
          v = b[i0] * (1.0f - fr) + b[i1] * fr;
          at++; if (at < 0 || at >= N) at = 0;
        }
        x[c] = v / topdB;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
