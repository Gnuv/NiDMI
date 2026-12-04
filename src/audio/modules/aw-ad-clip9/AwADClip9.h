#pragma once
/* ADCLIP9 (MESURES §424) — Airwindows' ADClip9 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the ninth ADClip: ClipOnly’s rounded clip under a ceiling, with a boost before it and three
 * modes — boost, matched loudness, or the clipped part only (to hear what it takes).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwADClip9 {
  enum { P_BOOST, P_MATCH, P_NOISE, P_CEILING, P_KIND, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], lastDry[2]; float inter[2][18]; float slew[2][34]; bool pos[2], neg[2]; uint32_t seed;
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
  static inline float side(float x, float& last, float* inter, float* slew, bool& pos, bool& neg, float noise, float level, float ceil, int spacing) {
    if (pos) { if (x < last) last = level * noise + x * (1.0f - noise); else last = ceil; }
    pos = false;
    if (x > level) { pos = true; x = level * noise + last * (1.0f - noise); }
    if (neg) { if (x > last) last = -level * noise + x * (1.0f - noise); else last = -ceil; }
    neg = false;
    if (x < -level) { neg = true; x = -level * noise + last * (1.0f - noise); }
    slew[spacing * 2] = fabsf(last - x);
    for (int k = spacing * 2; k > 0; k--) slew[k - 1] = slew[k];
    inter[spacing] = x; x = last;
    for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
    last = inter[0];
    if (pos || neg) { for (int k = spacing; k > 0; k--) last += inter[k]; last /= (float)spacing; }
    float finalSlew = 0.0f;
    for (int k = spacing * 2; k >= 0; k--) if (finalSlew < slew[k]) finalSlew = slew[k];
    const float post = ceil / (1.0f + finalSlew * 1.3986013f);
    if (x > post) x = post; if (x < -post) x = -post;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float boost = s->p[P_BOOST]; (void)boost;
    const float match = s->p[P_MATCH]; (void)match;
    const float noise = s->p[P_NOISE]; (void)noise;
    const float ceiling = s->p[P_CEILING]; (void)ceiling;
    const float kind = s->p[P_KIND]; (void)kind;
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float inputGain = powf(10.0f, boost / 20.0f), matchGain = powf(10.0f, match / 20.0f);
    const float level = 1.0f - (1.0f - noise) * (1.0f - noise);
    const float ceil = 1.0f - (1.0f - ceiling) * (1.0f - ceiling);
    const int md = (int)lrintf(kind);
    const float g = md == 1 ? matchGain : inputGain;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l *= g; r *= g;
      const float overL = z.lastDry[0], overR = z.lastDry[1];
      z.lastDry[0] = l; z.lastDry[1] = r;
      l = side(l, z.last[0], z.inter[0], z.slew[0], z.pos[0], z.neg[0], 1.0f - rnd(z.seed) * (1.0f - level), level, ceil, spacing);
      r = side(r, z.last[1], z.inter[1], z.slew[1], z.pos[1], z.neg[1], 1.0f - rnd(z.seed) * (1.0f - level), level, ceil, spacing);
      if (md == 1) { l /= matchGain; r /= matchGain; }
      else if (md == 2) { l = (l - overL) / inputGain; r = (r - overR) / inputGain; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
