#pragma once
/* SUBTIGHT (MESURES §423) — Airwindows' SubTight (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: tightens the sub-bass: a chain of sine-slew stages finds the deep lows, and they are taken away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSubTight {
  enum { P_TRIM, P_STEEP, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float sub[2][22];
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
    const float trim = s->p[P_TRIM]; (void)trim;
    const float steep = s->p[P_STEEP]; (void)steep;
    int stages = (int)(steep * steep * 16.0f); if (stages < 1) stages = 1;
    const float subTrim = powf(trim * 0.3f + steep * steep * 0.2f, (float)stages) / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float sv = x[c] * subTrim;
        for (int k = 0; k < stages; k++) {
          const float sc = 0.5f + fabsf(sv * 0.5f);
          sv = z.sub[c][k] + sinf(z.sub[c][k] - sv) * sc;
          z.sub[c][k] = sv * sc;
        }
        if (stages % 2 > 0) sv = -sv;
        sv = sv > 0.25f ? 0.25f : (sv < -0.25f ? -0.25f : sv);
        x[c] -= sv * 16.0f;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
