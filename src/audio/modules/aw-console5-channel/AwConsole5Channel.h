#pragma once
/* CONSOLE5CHANNEL (MESURES §426) — Airwindows' Console5Channel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the channel of Console5: the arcsine of each step, the steps summed back, then a sine — with a slow
 * servo and a bass trim, the input chased smoothly.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole5Channel {
  enum { P_INPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastS[2], lastFX[2], iirC[2]; float chase, setting, speed;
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
    z.chase = -90.0f; z.setting = -90.0f; z.speed = 350.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float servo = 0.0000001f / overallscale, bassTrim = 0.005f / overallscale;
    if (z.setting != input) { z.speed *= 2.0f; z.setting = input; }
    if (z.speed > 2500.0f) z.speed = 2500.0f;
    if (z.chase < 0.0f) z.chase = input;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.speed *= 0.9999f; z.speed -= 0.01f; if (z.speed < 350.0f) z.speed = 350.0f;
      z.chase = ((z.chase * z.speed) + input) / (z.speed + 1.0f);
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c];
        if (z.chase != 1.0f) x *= z.chase;
        float dif = z.lastS[c] - x; z.lastS[c] = x;
        dif = dif > 1.0f ? 1.0f : (dif < -1.0f ? -1.0f : dif);
        dif = z.lastFX[c] + asinf(dif);
        z.iirC[c] += x - dif;
        x = dif;
        float& fx = z.lastFX[c]; fx = x;
        fx = fx > 1.0f ? 1.0f : (fx < -1.0f ? -1.0f : fx);
        const float nz = (fabsf(fx) - 1.0f) * (fabsf(fx) - 1.0f);
        if (z.iirC[c] > 0.0f) z.iirC[c] -= servo;
        if (z.iirC[c] < 0.0f) z.iirC[c] += servo;
        fx += z.iirC[c] * 0.0000005f;
        fx *= 1.0f - (nz * bassTrim);
        x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);
        x = sinf(x);
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
