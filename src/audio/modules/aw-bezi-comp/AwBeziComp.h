#pragma once
/* BEZICOMP (MESURES §419) — Airwindows' BeziComp (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a radical compressor without aliasing — the level read at a slow rate and rebuilt by a
 * Bézier curve; ClipOnly2 after it, its latency one 44.1 kHz sample.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBeziComp {
  enum { P_COMP, P_SPEED, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bezA, bezB, bezC, bezSamp, bezCycle;
    float lastL, lastR; float interL[17], interR[17];
    bool posL, negL, posR, negR;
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
    z.bezCycle = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float clipOnly(float x, float& last, bool& pos, bool& neg, float* inter, int spacing) {
    if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
    if (pos) { if (x < last) last = 0.7058208f + x * 0.2609148f; else last = 0.2491717f + last * 0.7390851f; }
    pos = false;
    if (x > 0.9549925859f) { pos = true; x = 0.7058208f + last * 0.2609148f; }
    if (neg) { if (x > last) last = -0.7058208f + x * 0.2609148f; else last = -0.2491717f + last * 0.7390851f; }
    neg = false;
    if (x < -0.9549925859f) { neg = true; x = -0.7058208f + last * 0.2609148f; }
    inter[spacing] = x;
    x = last;
    for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
    last = inter[0];
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float comp = s->p[P_COMP]; (void)comp;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float thresh = comp * comp * 64.0f;
    const float makeUp = sqrtf(thresh + 1.0f);
    float rez = (powf(speed, 6.0f) + 0.0001f) / overallscale; if (rez > 1.0f) rez = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      z.bezCycle += rez;
      z.bezSamp += (fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r)) * rez;   // fmaxf/fminf: not among the imports
      if (z.bezCycle > 1.0f) {
        z.bezCycle -= 1.0f;
        z.bezC = z.bezB; z.bezB = z.bezA; z.bezA = z.bezSamp; z.bezSamp = 0.0f;
      }
      const float CB = z.bezC * (1.0f - z.bezCycle) + z.bezB * z.bezCycle;
      const float BA = z.bezB * (1.0f - z.bezCycle) + z.bezA * z.bezCycle;
      const float CBA = (z.bezB + CB * (1.0f - z.bezCycle) + BA * z.bezCycle) * 0.5f;
      const float g = (1.0f - (CBA * thresh < 1.0f ? CBA * thresh : 1.0f)) * makeUp;
      l *= g; r *= g;
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      l = clipOnly(l, z.lastL, z.posL, z.negL, z.interL, spacing);
      r = clipOnly(r, z.lastR, z.posR, z.negR, z.interR, spacing);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
