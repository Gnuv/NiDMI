#pragma once
/* CLIPONLY3 (MESURES §420) — Airwindows' ClipOnly3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a safety clipper at −0.8 dB — its clipped samples rounded off by the next one (ClipOnly),
 * a slew-aware ceiling after it, its latency one 44.1 kHz sample.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwClipOnly3 {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2]; float inter[2][18]; float slew[2][34]; bool pos[2], neg[2]; uint32_t seed;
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
    z.seed = 0x6C8E9CF5u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static inline float side(float x, float& last, float* inter, float* slew, bool& pos, bool& neg, float noise, int spacing) {
    if (pos) { if (x < last) last = 0.9085097f * noise + x * (1.0f - noise); else last = 0.94f; }
    pos = false;
    if (x > 0.9085097f) { pos = true; x = 0.9085097f * noise + last * (1.0f - noise); }
    if (neg) { if (x > last) last = -0.9085097f * noise + x * (1.0f - noise); else last = -0.94f; }
    neg = false;
    if (x < -0.9085097f) { neg = true; x = -0.9085097f * noise + last * (1.0f - noise); }
    slew[spacing * 2] = fabsf(last - x);
    for (int k = spacing * 2; k > 0; k--) slew[k - 1] = slew[k];
    inter[spacing] = x; x = last;
    for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
    last = inter[0];
    if (pos || neg) { for (int k = spacing; k > 0; k--) last += inter[k]; last /= (float)spacing; }
    float finalSlew = 0.0f;
    for (int k = spacing * 2; k >= 0; k--) if (finalSlew < slew[k]) finalSlew = slew[k];
    const float post = 0.94f / (1.0f + finalSlew * 1.3986013f);
    if (x > post) x = post; if (x < -post) x = -post;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      l = side(l, z.last[0], z.inter[0], z.slew[0], z.pos[0], z.neg[0], 1.0f - rnd(z.seed) * 0.076f, spacing);
      r = side(r, z.last[1], z.inter[1], z.slew[1], z.pos[1], z.neg[1], 1.0f - rnd(z.seed) * 0.076f, spacing);
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
