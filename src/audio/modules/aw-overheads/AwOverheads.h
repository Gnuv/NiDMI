#pragma once
/* OVERHEADS (MESURES §423) — Airwindows' Overheads (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a compressor for drum overheads that hears the slope over a short span: transients duck the
 * gain, « Netteté » sets the span.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwOverheads {
  enum { P_COMPR, P_SHARP, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[2][130]; float gain; int count;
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
    z.gain = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float compr = s->p[P_COMPR]; (void)compr;
    const float sharp = s->p[P_SHARP]; (void)sharp;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float trim = compr * compr * compr + 1.0f; trim *= trim;
    const int offset = (int)(powf(sharp, 7.0f) * 16.0f * overallscale) + 1;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, dr = r;
      l *= trim; r *= trim;
      z.count--; if (z.count < 0 || z.count > 128) z.count = 128;
      z.buf[0][z.count] = l; z.buf[1][z.count] = r;
      int at = z.count + offset; if (at > 128) at -= 129;
      float cl = sinf(fabsf(l - z.buf[0][at]) * (trim - 1.0f) * 64.0f);
      z.gain *= 1.0f - cl; z.gain += (1.0f - cl) * cl;
      cl = sinf(fabsf(r - z.buf[1][at]) * (trim - 1.0f) * 64.0f);
      z.gain *= 1.0f - cl; z.gain += (1.0f - cl) * cl;
      if (z.gain > 1.0f) z.gain = 1.0f; if (z.gain < 0.0f) z.gain = 0.0f;
      l *= z.gain; r *= z.gain;
      if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + dr * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
