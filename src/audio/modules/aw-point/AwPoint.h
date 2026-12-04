#pragma once
/* POINT (MESURES §424) — Airwindows' Point (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a transient designer: two envelope followers of different speeds, their ratio as the gain —
 * more point, or more sustain.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPoint {
  enum { P_TRIM, P_POINT, P_REACTION, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float nib[2][2], nob[2][2]; bool flip;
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
    const float trim = s->p[P_TRIM]; (void)trim;
    const float point = s->p[P_POINT]; (void)point;
    const float reaction = s->p[P_REACTION]; (void)reaction;
    const float gaintrim = powf(10.0f, trim / 20.0f);
    float nibDiv = 1.0f / powf(reaction + 0.2f, 7.0f); nibDiv /= overallscale;
    float nobDiv;
    if (point > 0.0f) nobDiv = nibDiv / (1.001f - point);
    else nobDiv = nibDiv * (1.001f - (point * 0.75f) * (point * 0.75f));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      float factor = 0.0f;
      const int k = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        x[c] *= gaintrim;
        const float a = fabsf(x[c]);
        z.nib[c][k] = (z.nib[c][k] + a / nibDiv) / (1.0f + 1.0f / nibDiv);
        z.nob[c][k] = (z.nob[c][k] + a / nobDiv) / (1.0f + 1.0f / nobDiv);
        if (z.nob[c][k] > 0.0f) factor = z.nib[c][k] / z.nob[c][k];
        x[c] *= factor;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
