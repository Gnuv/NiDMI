#pragma once
/* AVERMATRIX (MESURES §423) — Airwindows' AverMatrix (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: moving averages in series: « Moyenne » sets their taps, « Profondeur » how many in a row — a
 * low-pass of odd, comb-like character; the last knob goes from inverted to wet.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAverMatrix {
  enum { P_AVERAGE, P_DEPTH, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][11][11];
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
    const float average = s->p[P_AVERAGE]; (void)average;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    float overalltaps = average * 9.0f + 1.0f, taps = overalltaps;
    const float overallpoles = depth * 9.0f + 1.0f;
    const int yLimit = (int)floorf(overallpoles) + 1;
    const float yPartial = overallpoles - floorf(overallpoles);
    const float wet = inv_wet;                                 // upstream: C·2 − 1, its knob 0..1
    float f[11]; int xLimit = 1;
    for (int x = 0; x < 11; x++) { if (taps > 1.0f) { f[x] = 1.0f; taps -= 1.0f; xLimit++; } else { f[x] = taps; taps = 0.0f; } }
    if (xLimit > 9) xLimit = 9;
    if (overalltaps < 1.0f) overalltaps = 1.0f;
    for (int x = 0; x < xLimit; x++) f[x] /= overalltaps;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float v[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = v[c];
        float prev = 0.0f;
        for (int y = 0; y < yLimit; y++) {
          for (int x = xLimit; x >= 0; x--) z.b[c][x + 1][y] = z.b[c][x][y];
          z.b[c][0][y] = prev = v[c];
          v[c] = 0.0f;
          for (int x = 0; x < xLimit; x++) v[c] += z.b[c][x][y] * f[x];
        }
        v[c] = prev * (1.0f - yPartial) + v[c] * yPartial;
        v[c] = v[c] * wet + dry * (1.0f - wet);
      }
      l = v[0]; r = v[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
