#pragma once
/* ULAWDECODE (MESURES §423) — Airwindows' uLawDecode (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the µ-law expander: undoes uLawEncode — pair them around a lo-fi stage to hear its noise
 * shaped like a telephone’s.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwuLawDecode {
  enum { P_GAIN, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
    const float gain = s->p[P_GAIN]; (void)gain;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;

    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      l *= gain; r *= gain;
      l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l);
      r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
      l = l > 0.0f ? (powf(256.0f, l) - 1.0f) / 255.0f : (l < 0.0f ? -(powf(256.0f, -l) - 1.0f) / 255.0f : 0.0f);
      r = r > 0.0f ? (powf(256.0f, r) - 1.0f) / 255.0f : (r < 0.0f ? -(powf(256.0f, -r) - 1.0f) / 255.0f : 0.0f);
      if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
