#pragma once
/* PURESTCONSOLE2CHANNEL (MESURES §425) — Airwindows' PurestConsole2Channel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the purest console channel, with an ultrasonic lowpass before its sine: the encode of each
 * track.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestConsole2Channel {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bq[15];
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
  // PurestConsole2: an ultrasonic lowpass (30 kHz, DF1) before the console curve.
  static inline float pc2Biquad(float x, float* b, int o) {
    const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
    b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y;
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    z.bq[0] = 30000.0f / s->rate; z.bq[1] = 0.618033988749894848204586f;
    { const float K = tanf(3.14159265f * z.bq[0]); const float norm = 1.0f / (1.0f + K / z.bq[1] + K * K);
      z.bq[2] = K * K * norm; z.bq[3] = 2.0f * z.bq[2]; z.bq[4] = z.bq[2];
      z.bq[5] = 2.0f * (K * K - 1.0f) * norm; z.bq[6] = (1.0f - K / z.bq[1] + K * K) * norm; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      if (z.bq[0] < 0.49999f) { l = pc2Biquad(l, z.bq, 7); r = pc2Biquad(r, z.bq, 11); }
      l = sinf(l > 1.57079633f ? 1.57079633f : (l < -1.57079633f ? -1.57079633f : l));
      r = sinf(r > 1.57079633f ? 1.57079633f : (r < -1.57079633f ? -1.57079633f : r));
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
