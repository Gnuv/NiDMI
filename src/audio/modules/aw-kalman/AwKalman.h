#pragma once
/* KALMAN (MESURES §425) — Airwindows' Kalman (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a lowpass from a Kalman-like predictor: what the slope and its change foresee, trusted as far
 * as it was right — inverted, a highpass.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwKalman {
  enum { P_KALMAN, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float k[2][11];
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
  // Kalman: kal[] as upstream: 0-2 prevSamp/prevSlew/accSlew 1, 3-5 the same 2, 6-8 the same 3, 9 gain, 10 out.
  static inline float kalStep(float x, float* k, float kalman) {
    const float dryKal = x * (1.0f - kalman) * 0.777f;
    x = dryKal * (1.0f - kalman);
    k[7] += k[6] - k[3]; k[7] *= 0.5f;
    k[4] += k[3] - k[0]; k[4] *= 0.5f;
    k[1] += k[0] - x; k[1] *= 0.5f;
    k[5] += k[7] - k[4]; k[5] *= 0.5f;
    k[2] += k[4] - k[1]; k[2] *= 0.5f;
    k[8] += k[5] - k[2]; k[8] *= 0.5f;
    k[10] += k[0] + k[4] + k[8]; k[10] *= 0.5f;
    k[9] += fabsf(dryKal - k[10]) * kalman * 8.0f; k[9] *= 0.5f;
    if (k[9] > kalman * 0.5f) k[9] = kalman * 0.5f;
    k[10] += dryKal * (1.0f - (0.68f + (kalman * 0.157f)));
    k[6] = k[3]; k[3] = k[0];
    k[0] = (k[9] * k[10]) + ((1.0f - k[9]) * dryKal);
    if (k[0] > 1.0f) k[0] = 1.0f; if (k[0] < -1.0f) k[0] = -1.0f;
    return k[10];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float kalman = s->p[P_KALMAN]; (void)kalman;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    const float kk = 1.0f - kalman * kalman;
    float dry = 1.0f - inv_wet; if (dry > 1.0f) dry = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = l * dry + kalStep(l, z.k[0], kk) * inv_wet * 0.777f;
      r = r * dry + kalStep(r, z.k[1], kk) * inv_wet * 0.777f;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
