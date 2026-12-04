#pragma once
/* CONSOLE8CHANNELOUT (MESURES §425) — Airwindows' Console8ChannelOut (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the output of a Console8 channel: its fader into a sine, an ultrasonic lowpass, the sine again.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole8ChannelOut {
  enum { P_FADER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float trimA, trimB, f[5], sL[2], sR[2];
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
    z.trimA = z.trimB = 0.5f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // Console8 out: the sine encode twice around a fixed 24 kHz lowpass (TDF2, only above 49 kHz), the fader glided
  // across the block.
  static inline float c8Sin(float x) { return sinf(x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x)); }
  static inline float c8Fix(float x, const float* f, float& s1, float& s2) {
    const float y = x * f[0] + s1;
    s1 = x * f[1] - y * f[3] + s2;
    s2 = x * f[2] - y * f[4];
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float fader = s->p[P_FADER]; (void)fader;
    const bool hsr = s->rate > 49000.0f;
    { const float K = tanf(3.14159265f * (24000.0f / s->rate)); const float q = 3.51333709f;
      const float norm = 1.0f / (1.0f + K / q + K * K);
      z.f[0] = K * K * norm; z.f[1] = 2.0f * z.f[0]; z.f[2] = z.f[0]; z.f[3] = 2.0f * (K * K - 1.0f) * norm; z.f[4] = (1.0f - K / q + K * K) * norm; }
    z.trimA = z.trimB; z.trimB = fader * 2.0f; int c8n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float c8t = (float)c8n-- / (float)frames;
      const float trim = z.trimA * c8t + z.trimB * (1.0f - c8t);
      l = c8Sin(l * trim); r = c8Sin(r * trim);
      if (hsr) { l = c8Fix(l, z.f, z.sL[0], z.sL[1]); r = c8Fix(r, z.f, z.sR[0], z.sR[1]); }
      l = c8Sin(l * trim); r = c8Sin(r * trim);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
