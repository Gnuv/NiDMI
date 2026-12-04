#pragma once
/* TEXTURIZEMS (MESURES §426) — Airwindows' TexturizeMS (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Texturize on the mid and the side apart: a noise that follows each, its brightness, punch and
 * amount set for each.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTexturizeMS {
  enum { P_BRIGHT_M, P_PUNCHY_M, P_WET_M, P_BRIGHT_S, P_PUNCHY_S, P_WET_S, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][5]; bool fl[2][2]; uint32_t seed[2];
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
    z.fl[0][1] = z.fl[1][1] = true; z.seed[0] = 2463534242u; z.seed[1] = 88675123u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  // Texturize: one channel of its noise — a random walk turned at each zero crossing, let through where it slews.
  static inline float texOne(float x, float slewAmount, float dyn, float wet, float* st, bool* fl, uint32_t& seed) {
    // st: 0 last, 1 iir, 2 nA, 3 nB, 4 nC; fl: 0 polarity, 1 flip
    const float d = x;
    if (x < 0.0f) { if (fl[0]) fl[1] = st[2] < 0.0f; fl[0] = false; } else fl[0] = true;
    const float n = rnd(seed);
    if (fl[1]) st[2] += n; else st[2] -= n;
    fl[1] = !fl[1];
    x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    if (dyn < 0.4999f) x = (x * dyn * 2.0f) + (sinf(x) * (1.0f - (dyn * 2.0f)));
    if (dyn > 0.5001f) x = (asinf(x) * ((dyn * 2.0f) - 1.0f)) + (x * (1.0f - ((dyn * 2.0f) - 1.0f)));
    st[3] = sinf(st[2] * (0.2f - (dyn * 0.125f)) * fabsf(x));
    float slew = fabsf(x - st[0]) * slewAmount;
    st[0] = x * (0.86f - (dyn * 0.125f));
    if (slew > 1.0f) slew = 1.0f;
    float ii = slew * 2.472f; ii *= ii; if (ii > 1.0f) ii = 1.0f;
    st[1] = (st[1] * (1.0f - ii)) + (st[3] * ii);
    st[3] = (st[1] * slew) + (st[4] * (1.0f - slew));
    st[4] = st[3];
    return (st[4] * wet) + (d * (1.0f - wet));
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float bright_m = s->p[P_BRIGHT_M]; (void)bright_m;
    const float punchy_m = s->p[P_PUNCHY_M]; (void)punchy_m;
    const float wet_m = s->p[P_WET_M]; (void)wet_m;
    const float bright_s = s->p[P_BRIGHT_S]; (void)bright_s;
    const float punchy_s = s->p[P_PUNCHY_S]; (void)punchy_s;
    const float wet_s = s->p[P_WET_S]; (void)wet_s;
    const float slM = ((bright_m * bright_m * 4.0f) + 0.71f) / overallscale, dyM = punchy_m * punchy_m, wM = powf(wet_m, 5.0f);
    const float slS = ((bright_s * bright_s * 4.0f) + 0.71f) / overallscale, dyS = punchy_s * punchy_s, wS = powf(wet_s, 5.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float mid = l + r, side = l - r;
      mid = texOne(mid, slM, dyM, wM, z.st[0], z.fl[0], z.seed[0]);
      side = texOne(side, slS, dyS, wS, z.st[1], z.fl[1], z.seed[1]);
      l = (mid + side) / 2.0f; r = (mid - side) / 2.0f;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
