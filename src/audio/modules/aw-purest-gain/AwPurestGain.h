#pragma once
/* PURESTGAIN (MESURES §420) — Airwindows' PurestGain (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the purest gain — −40 to +24 dB, chased smoothly when it moves (faster the more it moves), and a
 * slow fader after it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestGain {
  enum { P_GAIN, P_SLOW_FADE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float gainchase, settingchase, gainBchase, chasespeed;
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
    z.gainchase = z.settingchase = z.gainBchase = -90.0f; z.chasespeed = 350.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float gain = s->p[P_GAIN]; (void)gain;
    const float slow_fade = s->p[P_SLOW_FADE]; (void)slow_fade;
    const float inputgain = gain;
    if (z.settingchase != inputgain) { z.chasespeed *= 2.0f; z.settingchase = inputgain; }
    if (z.chasespeed > 2500.0f) z.chasespeed = 2500.0f;
    if (z.gainchase < -60.0f) z.gainchase = powf(10.0f, inputgain / 20.0f);
    const float targetgain = powf(10.0f, z.settingchase / 20.0f);
    if (z.gainBchase < 0.0f) z.gainBchase = slow_fade;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.chasespeed *= 0.9999f; z.chasespeed -= 0.01f;
      if (z.chasespeed < 350.0f) z.chasespeed = 350.0f;
      z.gainchase = (z.gainchase * z.chasespeed + targetgain) / (z.chasespeed + 1.0f);
      z.gainBchase = (z.gainBchase * 4000.0f + slow_fade) / 4001.0f;
      const float g = z.gainchase * z.gainBchase;
      l *= g; r *= g;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
