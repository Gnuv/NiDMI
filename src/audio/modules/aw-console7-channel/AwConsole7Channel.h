#pragma once
/* CONSOLE7CHANNEL (MESURES §425) — Airwindows' Console7Channel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the Console7 channel: a 20 kHz lowpass, then a fader that drives a sine of x·|x| into the
 * encode, and comes back out the other side.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole7Channel {
  enum { P_FADER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float chase, speed, bq[15];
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
    z.chase = -1.0f; z.speed = 64.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // A DF1 lowpass biquad as Airwindows writes it: b[0] freq, b[1] Q, b[2..6] coefficients, 7-10 left, 11-14 right.
  static inline void lpSet(float* b, float freq, float q) {
    b[0] = freq; b[1] = q;
    const float K = tanf(3.14159265f * b[0]); const float norm = 1.0f / (1.0f + K / b[1] + K * K);
    b[2] = K * K * norm; b[3] = 2.0f * b[2]; b[4] = b[2]; b[5] = 2.0f * (K * K - 1.0f) * norm; b[6] = (1.0f - K / b[1] + K * K) * norm;
  }
  static inline float df1(float x, float* b, int o) {
    const float y = b[2] * x + b[3] * b[o] + b[4] * b[o + 1] - b[5] * b[o + 2] - b[6] * b[o + 3];
    b[o + 1] = b[o]; b[o] = x; b[o + 3] = b[o + 2]; b[o + 2] = y;
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float fader = s->p[P_FADER]; (void)fader;
    const float inputgain = fader * 1.272019649514069f;
    if (z.chase != inputgain) z.speed *= 2.0f;
    if (z.speed > (float)frames) z.speed = (float)frames;
    if (z.chase < 0.0f) z.chase = inputgain;
    lpSet(z.bq, 20000.0f / s->rate, 1.618033988749894848204586f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = df1(l, z.bq, 7); r = df1(r, z.bq, 11);
      z.speed *= 0.9999f; z.speed -= 0.01f; if (z.speed < 64.0f) z.speed = 64.0f;
      z.chase = ((z.chase * z.speed) + inputgain) / (z.speed + 1.0f);
      const float g3 = z.chase * z.chase * z.chase;
      if (z.chase != 1.0f) { l *= g3; r *= g3; }
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c] > 1.097f ? 1.097f : (x[c] < -1.097f ? -1.097f : x[c]);
        const float a = fabsf(v);
        x[c] = (sinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.8f + sinf(v) * 0.2f;
      }
      if (z.chase != 1.0f && z.chase != 0.0f) { x[0] /= z.chase; x[1] /= z.chase; }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
