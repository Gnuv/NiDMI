#pragma once
/* DRIVE (MESURES §424) — Airwindows' Drive (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the oldest Airwindows overdrive: a highpass, then the cubic soft-clip stage repeated as many
 * times as the drive asks.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDrive {
  enum { P_DRIVE, P_HIGHPASS, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iirA[2], iirB[2]; bool flip;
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
    z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float driveone = (drive * 2.0f) * (drive * 2.0f);
    const float iirAmount = highpass * highpass * highpass / overallscale;
    const float glitch = 0.60f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* q = z.flip ? z.iirA : z.iirB;
        q[c] = q[c] * (1.0f - iirAmount) + x[c] * iirAmount;
        float v = x[c] - q[c];
        v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        float o = driveone;
        while (o > glitch) { o -= glitch; v -= v * (fabsf(v) * glitch) * (fabsf(v) * glitch); v *= 1.0f + glitch; }
        v -= v * (fabsf(v) * o) * (fabsf(v) * o); v *= 1.0f + o;
        if (output < 1.0f) v *= output;
        if (dry_wet < 1.0f) v = d[c] * (1.0f - dry_wet) + v * dry_wet;
        x[c] = v;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
