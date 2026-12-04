#pragma once
/* PRESSURE4 (MESURES §426) — Airwindows' Pressure4 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Pressure4: a linked « mu » compressor — its speed itself follows the level (fast on loud, slow on quiet),
 * « Mu » bending the gain curve either way; a makeup gain from the threshold and a sine clip at the output.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPressure4 {
  enum { P_PRESSURE, P_SPEED, P_MU, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float muSpeed, muCoef; bool init;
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
    const float pressure = s->p[P_PRESSURE]; (void)pressure;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float mu = s->p[P_MU]; (void)mu;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float threshold = 1.0f - (pressure * 0.95f);
    const float makeup = 1.0f / threshold;
    const float release = powf(1.28f - speed, 5.0f) * 32768.0f / overallscale;
    const float fastest = sqrtf(release);
    float mew = (mu * 2.0f) - 1.0f;
    const bool positive = mew >= 0.0f;
    if (!positive) mew = -mew;
    const float unmew = 1.0f - mew;
    if (!z.init) { z.muSpeed = 10000.0f; z.muCoef = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l *= makeup; r *= makeup;
      float sense = fabsf(l); if (fabsf(r) > sense) sense = fabsf(r);
      if (sense > threshold) {
        const float vary = threshold / sense;
        const float att = sqrtf(fabsf(z.muSpeed));
        z.muCoef = ((z.muCoef * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
      } else {
        const float sq = z.muSpeed * z.muSpeed;
        z.muCoef = ((z.muCoef * (sq - 1.0f)) + 1.0f) / sq;
      }
      z.muSpeed = ((z.muSpeed * (z.muSpeed - 1.0f)) + fabsf(sense * release) + fastest) / z.muSpeed;
      float coef = positive ? z.muCoef * z.muCoef : sqrtf(fabsf(z.muCoef));
      coef = (coef * mew) + (z.muCoef * unmew);
      l *= coef * output; r *= coef * output;
      float br = fabsf(l); br = br > 1.57079633f ? 1.0f : sinf(br); l = l > 0.0f ? br : -br;
      br = fabsf(r); br = br > 1.57079633f ? 1.0f : sinf(br); r = r > 0.0f ? br : -br;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
