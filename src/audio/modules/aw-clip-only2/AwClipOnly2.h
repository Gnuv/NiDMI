#pragma once
/* CLIPONLY2 (MESURES §425) — Airwindows' ClipOnly2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a clipper that does nothing until the signal goes over −0.4 dB, and then only softens the
 * samples around the over — one 44.1 kHz sample of latency.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwClipOnly2 {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], mid[2][17]; bool pos[2], neg[2];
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
  // ClipOnly2: a clipper that only touches what goes over, softening the sample before and after, delayed by one
  // 44.1 kHz sample.
  static inline float co2(float x, float& last, float* mid, bool& pos, bool& neg, int spacing) {
    if (x > 4.0f) x = 4.0f; if (x < -4.0f) x = -4.0f;
    if (pos) { if (x < last) last = 0.7058208f + (x * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
    pos = false;
    if (x > 0.9549925859f) { pos = true; x = 0.7058208f + (last * 0.2609148f); }
    if (neg) { if (x > last) last = -0.7058208f + (x * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
    neg = false;
    if (x < -0.9549925859f) { neg = true; x = -0.7058208f + (last * 0.2609148f); }
    mid[spacing] = x;
    const float y = last;
    for (int k = spacing; k > 0; k--) mid[k - 1] = mid[k];
    last = mid[0];
    return y;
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
      l = co2(l, z.last[0], z.mid[0], z.pos[0], z.neg[0], spacing);
      r = co2(r, z.last[1], z.mid[1], z.pos[1], z.neg[1], spacing);
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
