#pragma once
/* AUTOPAN (MESURES §423) — Airwindows' AutoPan (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a panner that drifts: the two channels swing in opposite phase at a rate that wanders a little
 * each cycle.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAutoPan {
  enum { P_RATE, P_PHASE, P_WIDE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pos, drift; uint32_t seed;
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
    z.pos = 3.0f; z.drift = 0.4294967295f; z.seed = 0x9e3779b9u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float rate = s->p[P_RATE]; (void)rate;
    const float phase = s->p[P_PHASE]; (void)phase;
    const float wide = s->p[P_WIDE]; (void)wide;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float dr = rate * rate * rate * rate * 0.01f / overallscale;
    const float offset = 3.14159265f + phase * 6.283185307f;
    const float panlaw = 1.0f - wide * wide;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dl = l, drr = r;
      z.pos += z.drift * dr;
      if (z.pos > 6.283185307f || z.pos < 0.0f) {
        z.pos = z.pos > 6.283185307f ? 0.0f : 6.283185307f;
        z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
        z.drift = 0.4294967295f + (float)z.seed * 0.0000000000618f;
      }
      l *= sinf(z.pos) + 1.0f; r *= sinf(z.pos + offset) + 1.0f;
      const float mid = (l + r) * panlaw, side = l - r;
      l = (mid + side) * 0.25f; r = (mid - side) * 0.25f;
      if (dry_wet != 1.0f) { l = l * dry_wet + dl * (1.0f - dry_wet); r = r * dry_wet + drr * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
