#pragma once
/* DEHISS (MESURES §424) — Airwindows' DeHiss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a hiss gate: under the threshold, the sample is replaced by the previous one plus a
 * smoothed slope — the hiss averaged away, the sound left alone above it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeHiss {
  enum { P_THRESH, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float stored[2][2], diff[2][6], gate[2], raw[2], meanOut[2];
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
    z.gate[0] = z.gate[1] = 1.0f; z.raw[0] = z.raw[1] = 2.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float t2 = thresh * thresh, t4 = t2 * t2; const float threshold = t4 * t4 * thresh;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* st = z.stored[c]; float* df = z.diff[c];
        st[1] = st[0]; st[0] = x[c];
        for (int k = 5; k > 0; k--) df[k] = df[k - 1];
        df[0] = st[0] - st[1];
        float av[5]; av[0] = df[0] + df[1];
        for (int k = 1; k < 5; k++) av[k] = av[k - 1] + df[k + 1];
        for (int k = 0; k < 5; k++) av[k] /= (float)(k + 2);
        float mA = df[0], mB = df[0];
        for (int k = 4; k >= 0; k--) if (fabsf(av[k]) < fabsf(mB)) { mA = mB; mB = av[k]; }
        const float meanLast = z.meanOut[c];
        z.meanOut[c] = (mA + mB) / 2.0f;
        if (z.raw[c] > 0.0f) z.raw[c] -= 0.001f;
        if (fabsf(x[c]) > threshold) { z.gate[c] = 1.0f; z.raw[c] = 2.0f; }
        else { z.gate[c] *= 0.999f; if (threshold > 0.0f) z.gate[c] += fabsf(x[c]) / threshold * 0.001f; }
        if (!(fabsf(z.meanOut[c]) > threshold || fabsf(meanLast) > threshold)) st[0] = st[1] + z.meanOut[c] * z.gate[c];
        if (z.raw[c] < 1.0f) x[c] = x[c] * z.raw[c] + st[0] * (1.0f - z.raw[c]);
        if (dry_wet < 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
