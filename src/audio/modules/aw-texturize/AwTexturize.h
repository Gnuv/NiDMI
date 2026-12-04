#pragma once
/* TEXTURIZE (MESURES §426) — Airwindows' Texturize (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a noise that follows the sound: a random walk turned at each zero crossing, shaped by the level
 * and let through where the signal slews — texture, bright or punchy.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTexturize {
  enum { P_BRIGHT, P_PUNCHY, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], iir[2], nA[2], nB[2], nC[2]; bool pol[2], flip[2]; uint32_t seed[2];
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
    z.flip[0] = z.flip[1] = true; z.seed[0] = 2463534242u; z.seed[1] = 88675123u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    const float punchy = s->p[P_PUNCHY]; (void)punchy;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float slewAmount = ((bright * bright * 4.0f) + 0.71f) / overallscale;
    const float dyn = punchy * punchy;
    const float wet = powf(dry_wet, 5.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        if (x[c] < 0.0f) { if (z.pol[c]) z.flip[c] = z.nA[c] < 0.0f; z.pol[c] = false; } else z.pol[c] = true;
        const float n = rnd(z.seed[c]);
        if (z.flip[c]) z.nA[c] += n; else z.nA[c] -= n;
        z.flip[c] = !z.flip[c];
        x[c] = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
        if (dyn < 0.4999f) x[c] = (x[c] * dyn * 2.0f) + (sinf(x[c]) * (1.0f - (dyn * 2.0f)));
        if (dyn > 0.5001f) x[c] = (asinf(x[c]) * ((dyn * 2.0f) - 1.0f)) + (x[c] * (1.0f - ((dyn * 2.0f) - 1.0f)));
        z.nB[c] = sinf(z.nA[c] * (0.2f - (dyn * 0.125f)) * fabsf(x[c]));
        float slew = fabsf(x[c] - z.last[c]) * slewAmount;
        z.last[c] = x[c] * (0.86f - (dyn * 0.125f));
        if (slew > 1.0f) slew = 1.0f;
        float ii = slew * 2.472f; ii *= ii; if (ii > 1.0f) ii = 1.0f;
        z.iir[c] = (z.iir[c] * (1.0f - ii)) + (z.nB[c] * ii);
        z.nB[c] = (z.iir[c] * slew) + (z.nC[c] * (1.0f - slew));
        z.nC[c] = z.nB[c];
        x[c] = (z.nC[c] * wet) + (d[c] * (1.0f - wet));
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
