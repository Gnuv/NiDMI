#pragma once
/* CONSOLE4BUSS (MESURES §425) — Airwindows' Console4Buss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the Console4 buss: adds x·|x|² back, less as the signal slews — the decode of Console4Channel.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole4Buss {
  enum { P_GAIN, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float chase, setting, speed, last[2];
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
    z.chase = z.setting = -90.0f; z.speed = 350.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // Console4: the gain chased at a speed that doubles when it moves, back to 350 as it settles.
  static inline float c4Chase(float gain, float& chase, float& setting, float& speed) {
    speed *= 0.9999f; speed -= 0.01f; if (speed < 350.0f) speed = 350.0f;
    chase = ((chase * speed) + gain) / (speed + 1.0f);
    return chase;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float gain = s->p[P_GAIN]; (void)gain;
    if (z.setting != gain) { z.speed *= 2.0f; z.setting = gain; }
    if (z.speed > 2500.0f) z.speed = 2500.0f;
    if (z.chase < 0.0f) z.chase = gain;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float g = c4Chase(gain, z.chase, z.setting, z.speed);
      if (g != 1.0f) { l *= g; r *= g; }
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float half = x[c] * fabsf(x[c]) * fabsf(x[c]);
        float slew = fabsf(x[c] - z.last[c]) * overallscale; if (slew > 1.0f) slew = 1.0f;
        half *= (1.0f - slew);
        z.last[c] = x[c];
        x[c] += half;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
