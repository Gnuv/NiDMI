#pragma once
/* DISTANCE3 (MESURES §424) — Airwindows' Distance3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: sound heard from far away: three stages of air absorption (a slew-dependent lowpass), each
 * followed by Discontinuity’s loud-air distortion — miles, and the dB full scale stands for.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDistance3 {
  enum { P_DISTANCE, P_TOP_DB, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastclamp[2][3], clampv[2][3], prev[2][3], last[2][3], buf[2][3][95], pos[2][3]; int at[2][3]; float lastTop;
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
    const float distance = s->p[P_DISTANCE]; (void)distance;
    const float top_db = s->p[P_TOP_DB]; (void)top_db;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const int N = 90;
    const float softslew = (distance * 100.0f + 0.5f) * overallscale;
    const float outslew = softslew * (1.0f - distance * 0.333f);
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
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c];
        for (int k = 0; k < 3; k++) {
          v *= softslew;
          z.lastclamp[c][k] = z.clampv[c][k]; z.clampv[c][k] = v - z.last[c][k];
          const float post = fabsf(z.clampv[c][k] - z.lastclamp[c][k]) + softslew / 2.0f;
          if (k > 0) z.last[c][k] = v;
          v /= k == 2 ? softslew : outslew;
          v += z.prev[c][k] * post;
          v /= post + 1.0f;
          z.prev[c][k] = v;
          v *= topdB;
          v = v < -0.222f ? -0.222f : (v > 0.222f ? 0.222f : v);
          float* b = z.buf[c][k]; int& at = z.at[c][k]; float& p = z.pos[c][k];
          b[at] = v; p *= 0.5f; p += fabsf((v * ((v * 0.25f) - 0.5f)) * 0.5f);
          int dly = (int)floorf(p * (float)N);
          const float fr = p * (float)N - (float)dly;
          int i0 = at - dly; if (i0 < 0) i0 += N;
          int i1 = at - dly - 1; if (i1 < 0) i1 += N;
          v = b[i0] * (1.0f - fr) + b[i1] * fr;
          at++; if (at < 0 || at >= N) at = 0;
          v /= topdB;
        }
        if (dry_wet < 1.0f) v = d[c] * (1.0f - dry_wet) + v * dry_wet;
        x[c] = v;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
