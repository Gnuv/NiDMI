#pragma once
/* FLUTTER2 (MESURES §419) — Airwindows' Flutter2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the flutter of a tape transport — a delay of up to 1 000 samples swept by a sine.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFlutter2 {
  enum { P_FLUTTER, P_SPEED, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dL[1002], dR[1002]; float sweepL, sweepR, nextL, nextR; int gcount; uint32_t seed;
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
    z.sweepL = z.sweepR = 3.14159265f; z.nextL = z.nextR = 0.5f; z.gcount = 0; z.seed = 0x2545F491u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static inline float tap(const float* d, int gcount, float offset) {
    const int count = gcount + (int)floorf(offset);
    const float frac = offset - floorf(offset);
    return d[count - (count > 999 ? 1000 : 0)] * (1.0f - frac) + d[count + 1 - (count + 1 > 999 ? 1000 : 0)] * frac;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float flutter = s->p[P_FLUTTER]; (void)flutter;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float flutDepth = powf(flutter, 4.0f) * overallscale * 90.0f; if (flutDepth > 498.0f) flutDepth = 498.0f;
    const float flutFrequency = 0.02f * speed * speed * speed / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      if (z.gcount < 0 || z.gcount > 999) z.gcount = 999;
      z.dL[z.gcount] = l;
      float offset = flutDepth + flutDepth * sinf(z.sweepL);
      z.sweepL += z.nextL * flutFrequency;
      if (z.sweepL > 6.28318531f) { z.sweepL -= 6.28318531f; z.nextL = 0.24f + rnd(z.seed) * 0.74f; }
      l = tap(z.dL, z.gcount, offset);
      z.dR[z.gcount] = r;
      offset = flutDepth + flutDepth * sinf(z.sweepR);
      z.sweepR += z.nextR * flutFrequency;
      if (z.sweepR > 6.28318531f) { z.sweepR -= 6.28318531f; z.nextR = 0.24f + rnd(z.seed) * 0.74f; }
      r = tap(z.dR, z.gcount, offset);
      z.gcount--;
      l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
