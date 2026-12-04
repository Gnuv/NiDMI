#pragma once
/* COILS2 (MESURES §426) — Airwindows' Coils2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Coils2: the saturation of a transformer core — what a bandpass leaves behind, lowpassed, saturated with
 * hysteresis, added back; « Cheapness » the smaller core.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCoils2 {
  enum { P_SATURATE, P_CHEAP, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bA[2][2], bB[2][2], hyst[2];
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
    const float saturate = s->p[P_SATURATE]; (void)saturate;
    const float cheap = s->p[P_CHEAP]; (void)cheap;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float dist = (1.0f - saturate) * (1.0f - saturate); if (dist < 0.0001f) dist = 0.0001f;
    const float fA = 600.0f / s->rate, qA = 0.01f + (cheap * cheap * 0.5f);
    const float iirAmt = qA / overallscale;
    float K = tanf(3.14159265f * fA), norm = 1.0f / (1.0f + K / qA + K * K);
    const float a2 = K / qA * norm, a4 = -a2, a5 = 2.0f * (K * K - 1.0f) * norm, a6 = (1.0f - K / qA + K * K) * norm;
    const float fB = (21890.0f - (qA * 890.0f)) / s->rate, qB = 0.89f;
    K = tanf(3.14159265f * fB); norm = 1.0f / (1.0f + K / qB + K * K);
    const float b2 = K * K * norm, b3 = 2.0f * b2, b4 = b2, b5 = 2.0f * (K * K - 1.0f) * norm, b6 = (1.0f - K / qB + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c]; float x = d;
        if (fA < 0.49999f) {
          const float t = (x * a2) + z.bA[c][0];
          z.bA[c][0] = -(t * a5) + z.bA[c][1];
          z.bA[c][1] = (x * a4) - (t * a6);
          x = t;
        }
        float diff = (d - x) / dist;
        if (fB < 0.49999f) {
          const float t = (diff * b2) + z.bB[c][0];
          z.bB[c][0] = (diff * b3) - (t * b5) + z.bB[c][1];
          z.bB[c][1] = (diff * b4) - (t * b6);
          diff = t;
        }
        float& h = z.hyst[c];
        h = (h * (1.0f - iirAmt)) + (diff * iirAmt);
        if (fabsf(h) < 1.18e-37f) h = 0.0f; else diff -= h;
        diff = diff > 1.571f ? 1.571f : (diff < -1.571f ? -1.571f : diff);
        h = h > 1.571f ? 1.571f : (h < -1.571f ? -1.571f : h);
        x += (sinf(diff) - sinf(h)) * dist;
        io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
