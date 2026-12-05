#pragma once
/* DRUMSLAM (MESURES §426) — Airwindows' DrumSlam (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DrumSlam: a three-band drum smasher — lows and highs cubic-limited, the mids through a skewed double sine
 * clipper driven by their own slope; two filter sets alternate sample by sample.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDrumSlam {
  enum { P_DRIVE, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2][8]; float last[2]; bool flip;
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

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float aL = 0.0819f / overallscale, aH = 0.377933067f / overallscale;
    const float dr = (drive * 3.0f) + 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* s = z.iir[c] + (z.flip ? 0 : 2);
        float* h = z.iir[c] + (z.flip ? 4 : 6);
        const float dry = io[c];
        const float v = dry * dr;
        s[0] = (s[0] * (1.0f - aL)) + (v * aL);
        s[1] = (s[1] * (1.0f - aL)) + (s[0] * aL);
        float lo = s[1];
        h[0] = (h[0] * (1.0f - aH)) + (v * aH);
        h[1] = (h[1] * (1.0f - aH)) + (h[0] * aH);
        float mid = h[1] - s[1];
        float hi = v - h[1];
        if (lo > 1.0f) lo = 1.0f; if (lo < -1.0f) lo = -1.0f;
        lo -= lo * (fabsf(lo) * 0.448f) * (fabsf(lo) * 0.448f);
        lo *= dr;
        if (hi > 1.0f) hi = 1.0f; if (hi < -1.0f) hi = -1.0f;
        hi -= hi * (fabsf(hi) * 0.599f) * (fabsf(hi) * 0.599f);
        hi *= dr;
        mid *= dr;
        float skew = mid - z.last[c];
        z.last[c] = mid;
        float br = fabsf(skew);
        if (br > 3.1415926f) br = 3.1415926f;
        br = sinf(br);
        skew = (skew > 0.0f ? br : -br) * 3.1415926f;
        skew *= mid * 1.557079633f;
        br = fabsf(mid) + skew;
        if (br > 1.57079633f) br = 1.57079633f;
        br = sinf(br) * dr + skew;
        if (br > 1.57079633f) br = 1.57079633f;
        br = sinf(br);
        mid = mid > 0.0f ? br : -br;
        const float w = ((lo + mid + hi) / dr) * output;
        io[c] = (w * dry_wet) + (dry * (1.0f - dry_wet));
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
