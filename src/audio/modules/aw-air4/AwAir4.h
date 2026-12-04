#pragma once
/* AIR4 (MESURES §426) — Airwindows' Air4 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Air4: the air band from a predictor of the next sample (slews and accelerations of four past ones),
 * its ground below it, and a slew clamp (« Sinew ») that darkens what is too steep.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAir4 {
  enum { P_AIR, P_GND, P_DARK_F, P_RATIO, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pvA[2][4], gain[2], gndavg[2], last[2];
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
    const float air = s->p[P_AIR]; (void)air;
    const float gnd = s->p[P_GND]; (void)gnd;
    const float dark_f = s->p[P_DARK_F]; (void)dark_f;
    const float ratio = s->p[P_RATIO]; (void)ratio;
    float airGain = air * 2.0f;
    if (airGain > 1.0f) airGain = powf(airGain, 3.0f + sqrtf(overallscale));
    const float gndGain = gnd * 2.0f, thresh = dark_f * dark_f / overallscale, depth = ratio;
    const float gainMax = 0.3f * sqrtf(overallscale);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c]; float* a = z.pvA[c];
        const float s4 = a[3] - a[2], s3 = a[2] - a[1], s2 = a[1] - a[0], s1 = a[0] - d;
        const float ac3 = s4 - s3, ac2 = s3 - s2, ac1 = s2 - s1;
        const float b2 = ac3 - ac2, b1 = ac2 - ac1;
        const float o = -(a[0] + s3 + b2 - ((b2 + b1) * 0.5f));
        z.gain[c] *= 0.5f; z.gain[c] += fabsf(d - o) * 0.5f;
        if (z.gain[c] > gainMax) z.gain[c] = gainMax;
        a[3] = a[2]; a[2] = a[1]; a[1] = a[0];
        a[0] = (z.gain[c] * o) + d;
        float g = d - ((o * 0.5f) + (d * (0.457f - (0.017f * overallscale))));
        const float t = (g + z.gndavg[c]) * 0.5f; z.gndavg[c] = g; g = t;
        io[c] = ((d - g) * airGain) + (g * gndGain);
      }
      for (int c = 0; c < 2; c++) {
        float t = io[c] > 1.0f ? 1.0f : (io[c] < -1.0f ? -1.0f : io[c]);
        float& ls = z.last[c];
        const float sinew = thresh * cosf(ls * ls);
        if (t - ls > sinew) t = ls + sinew;
        if (-(t - ls) > sinew) t = ls - sinew;
        ls = t > 1.0f ? 1.0f : (t < -1.0f ? -1.0f : t);
        io[c] = (io[c] * (1.0f - depth)) + (ls * depth);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
