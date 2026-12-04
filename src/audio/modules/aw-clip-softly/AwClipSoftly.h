#pragma once
/* CLIPSOFTLY (MESURES §423) — Airwindows' ClipSoftly (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a sine clipper that slows down as it clips — softer than ClipOnly, one 44.1 kHz sample late.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwClipSoftly {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], inter[2][17];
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
  static inline float latency(float x, float& last, float* inter, int spacing) {
    inter[spacing] = x; x = last;
    for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
    last = inter[0];
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float sp = fabsf(x[c]); sp = sp < 1.0f ? 1.0f : 1.0f / sp;
        float v = x[c] > 1.57079633f ? 1.57079633f : (x[c] < -1.57079633f ? -1.57079633f : x[c]);
        v = sinf(v) * 0.9549925859f;
        v = v * sp + z.last[c] * (1.0f - sp);
        x[c] = latency(v, z.last[c], z.inter[c], spacing);
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
