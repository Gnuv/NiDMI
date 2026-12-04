#pragma once
/* WOLFBOT (MESURES §424) — Airwindows' Wolfbot (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a fixed bandpass made of two Kalman filters — one taking the lows out, one keeping them — a
 * guitar cabinet’s band, soft-clipped by a sine.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwWolfbot {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hp[2][11], lp[2][11];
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
  // k: prevSamp1, prevSlew1, accSlew1, prevSamp2, prevSlew2, accSlew2, prevSamp3, prevSlew3, accSlew3, gain, out
  static inline float kalman(float* k, float x, float kal) {
    const float dryKal = x * (1.0f - kal) * 0.777f;
    x = dryKal * (1.0f - kal);
    k[7] += k[6] - k[3]; k[7] *= 0.5f;
    k[4] += k[3] - k[0]; k[4] *= 0.5f;
    k[1] += k[0] - x;    k[1] *= 0.5f;
    k[5] += k[7] - k[4]; k[5] *= 0.5f;
    k[2] += k[4] - k[1]; k[2] *= 0.5f;
    k[8] += k[5] - k[2]; k[8] *= 0.5f;
    k[10] += k[0] + k[4] + k[8]; k[10] *= 0.5f;
    k[9] += fabsf(dryKal - k[10]) * kal * 8.0f; k[9] *= 0.5f;
    if (k[9] > kal * 0.5f) k[9] = kal * 0.5f;
    k[10] += dryKal * (1.0f - (0.68f + kal * 0.157f));
    k[6] = k[3]; k[3] = k[0];
    k[0] = k[9] * k[10] + (1.0f - k[9]) * dryKal;
    if (k[0] > 1.0f) k[0] = 1.0f; if (k[0] < -1.0f) k[0] = -1.0f;
    return k[10];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float kalHP = 1.0f - 0.004225f / overallscale, kalLP = 1.0f - 0.954529f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c] + kalman(z.hp[c], x[c], kalHP) * -0.777f;
        x[c] = sinf(kalman(z.lp[c], v, kalLP) * 0.7943f) * 1.2589f;
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
