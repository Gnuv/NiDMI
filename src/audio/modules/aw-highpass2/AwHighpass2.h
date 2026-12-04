#pragma once
/* HIGHPASS2 (MESURES §424) — Airwindows' Highpass2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the simplest highpass, made better: up to four one-pole stages, the cutoff bending with the
 * level — loose or tight.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHighpass2 {
  enum { P_FREQ, P_TIGHT, P_POLES, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2][8]; bool flip;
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
    z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // Highpass2 / Lowpass2: up to four one-pole stages (poles 0-4, the last partial), two sets interleaved; the cutoff
  // bends with the level (soft / hard).
  static inline float p2Stage(float x, float& iir, float amt, float w, bool high) {
    iir = iir * (1.0f - amt) + x * amt;
    return ((high ? x - iir : iir) * w) + x * (1.0f - w);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float tight = s->p[P_TIGHT]; (void)tight;
    const float poles = s->p[P_POLES]; (void)poles;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float iirAmount = freq; if (iirAmount < 0.0000001f) iirAmount = 0.0000001f; if (iirAmount > 1.0f) iirAmount = 1.0f;
    float tt = tight; if (tt < 0.0f) tt *= 0.5f;
    float w[4] = {1.0f, 1.0f, 1.0f, poles};
    if (w[3] < 1.0f) { w[0] = w[3]; w[1] = w[2] = w[3] = 0.0f; }
    else if (w[3] < 2.0f) { w[1] = w[3] - 1.0f; w[2] = w[3] = 0.0f; }
    else if (w[3] < 3.0f) { w[2] = w[3] - 2.0f; w[3] = 0.0f; }
    else w[3] -= 3.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      const int a = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        float off = tt > 0.0f ? (1.0f - tt) + fabsf(x[c]) * tt : (1.0f + tt) + (1.0f - fabsf(x[c])) * tt;
        off = off < 0.0000001f ? 0.0000001f : (off > 1.0f ? 1.0f : off);
        const float amt = off * iirAmount;
        for (int k = 0; k < 4; k++) if (w[k] > 0.0f) x[c] = p2Stage(x[c], z.iir[c][k * 2 + a], amt, w[k], true);
        if (dry_wet < 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
