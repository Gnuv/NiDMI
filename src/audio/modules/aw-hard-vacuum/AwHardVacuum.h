#pragma once
/* HARDVACUUM (MESURES §426) — Airwindows' HardVacuum (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: HardVacuum: a tube-like distortion in stages (up to four, « Drive »), « Warmth » making it asymmetrical, « Aura »
 * a skew from the slew of the signal that brightens what moves.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHardVacuum {
  enum { P_DRIVE, P_WARMTH, P_AURA, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2];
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
    const float warmth = s->p[P_WARMTH]; (void)warmth;
    const float aura = s->p[P_AURA]; (void)aura;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float multistage = drive * 2.0f; if (multistage > 1.0f) multistage *= multistage;
    const float invwarmth = 1.0f - warmth, warm = warmth / 1.57079633f, auraV = aura * 3.1415926f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float v = d;
        float skew = v - z.last[c]; z.last[c] = v;
        float br = fabsf(skew); if (br > 3.1415926f) br = 3.1415926f; br = sinf(br);
        skew = (skew > 0.0f ? br : -br) * auraV;
        skew *= v * 1.557079633f;
        for (float cd = multistage; cd > 0.0f; cd -= 1.0f) {
          const float dr = cd > 1.0f ? 1.557079633f : cd * (1.0f + (0.557079633f * invwarmth));
          const float pos = dr - warm, neg = dr + warm;
          br = fabsf(v) + skew; if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
          br = (br * dr) + skew; if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
          v = v > 0.0f ? (v * (1.0f - pos + skew)) + (br * (pos + skew)) : (v * (1.0f - neg + skew)) - (br * (neg + skew));
        }
        if (output != 1.0f) v *= output;
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
