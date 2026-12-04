#pragma once
/* PDBUSS (MESURES §425) — Airwindows' PDBuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the PurestDrive buss: the arcsine decode, with a sine pushed in as far as the signal and its
 * previous sample are loud — drive says how much.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPDBuss {
  enum { P_GAIN, P_DRIVE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float chase, setting, speed, prev[2];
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

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float gain = s->p[P_GAIN]; (void)gain;
    const float drive = s->p[P_DRIVE]; (void)drive;
    if (z.setting != gain) { z.speed *= 2.0f; z.setting = gain; }
    if (z.speed > 2500.0f) z.speed = 2500.0f;
    if (z.chase < 0.0f) z.chase = gain;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.speed *= 0.9999f; z.speed -= 0.01f; if (z.speed < 350.0f) z.speed = 350.0f;
      z.chase = ((z.chase * z.speed) + gain) / (z.speed + 1.0f);
      if (z.chase != 1.0f) { l *= z.chase; r *= z.chase; }
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        x[c] = asinf(x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]));
        const float dry = x[c];
        x[c] = sinf(x[c]);
        const float apply = (fabsf(z.prev[c] + x[c]) / 2.0f) * drive;
        x[c] = dry * (1.0f - apply) + x[c] * apply;
        z.prev[c] = sinf(dry);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
