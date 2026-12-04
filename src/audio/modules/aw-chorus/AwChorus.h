#pragma once
/* CHORUS (MESURES §426) — Airwindows' Chorus (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Chorus: a chorus of one sine-swept delay, the « air » treble restored before it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChorus {
  enum { P_SPEED, P_RANGE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dl[2][16386]; float sweep; int gcount; float aPrev[2], aEven[2], aOdd[2]; bool flip;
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
    z.sweep = 1.570796327f; z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  // Airwindows' "air" treble restoration (Chorus, Vibrato): an odd/even split of the slew.
  static inline float airOne(float x, float& prev, float& even, float& odd, bool flip, float amt) {
    float f = prev - x;
    if (flip) { even += f; odd -= f; f = even; } else { odd += f; even -= f; f = odd; }
    odd = (odd - ((odd - even) / 256.0f)) / 1.0001f;
    even = (even - ((even - odd) / 256.0f)) / 1.0001f;
    prev = x;
    return x + f * amt;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float range = s->p[P_RANGE]; (void)range;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float sp = powf(speed, 4.0f) * 0.001f * overallscale;
    const int lim = (int)(16386 * 0.499f);
    const float rg = powf(range, 4.0f) * lim * 0.499f, mod = rg * dry_wet;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) io[c] = airOne(io[c], z.aPrev[c], z.aEven[c], z.aOdd[c], z.flip, dry_wet);
      if (z.gcount < 1 || z.gcount > lim) z.gcount = lim;
      int cnt = z.gcount;
      for (int c = 0; c < 2; c++) z.dl[c][cnt + lim] = z.dl[c][cnt] = io[c];
      z.gcount--;
      const float off = rg + (mod * sinf(z.sweep));
      cnt += (int)floorf(off); const float fr = off - floorf(off);
      for (int c = 0; c < 2; c++) {
        const float* p = z.dl[c];
        float x = p[cnt] * (1.0f - fr) + p[cnt + 1] + (p[cnt + 2] * fr);
        x -= ((p[cnt] - p[cnt + 1]) - (p[cnt + 1] - p[cnt + 2])) / 50.0f;
        x *= 0.5f;
        io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d[c] * (1.0f - dry_wet)) : x;
      }
      z.sweep += sp; if (z.sweep > 6.283185307f) z.sweep -= 6.283185307f;
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
