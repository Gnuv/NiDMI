#pragma once
/* PODCAST (MESURES §426) — Airwindows' Podcast (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Podcast: five chained compressor gains per side, each faster than the last, riding the level up to « Boost »;
 * a hard ceiling at 0.999.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPodcast {
  enum { P_BOOST, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float cg[2][5]; bool init;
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
    const float boost = s->p[P_BOOST]; (void)boost;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float compress = 1.0f + (boost * boost);
    float sp[5];
    sp[0] = (64.0f / (compress * compress)) * overallscale;
    sp[1] = sp[0] * 1.4f; sp[2] = sp[1] * 1.5f; sp[3] = sp[2] * 1.6f; sp[4] = sp[3] * 1.7f;
    if (!z.init) { for (int c = 0; c < 2; c++) for (int i = 0; i < 5; i++) z.cg[c][i] = 2.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float dry = v;
        for (int i = 0; i < 5; i++) {
          v *= z.cg[c][i];
          float t = fabsf(v) * 4.7f; if (t > 4.7f) t = 4.7f;
          t = sinf(t);
          if (t < 0.0f) t *= 8.0f;
          if (t < -4.2f) t = -4.2f;
          z.cg[c][i] += t / sp[4 - i];
          if (z.cg[c][i] > compress) z.cg[c][i] = compress;
        }
        if (compress > 1.0f) v /= compress;
        v = (v * dry_wet) + (dry * (1.0f - dry_wet));
        if (v > 0.999f) v = 0.999f;
        if (v < -0.999f) v = -0.999f;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
