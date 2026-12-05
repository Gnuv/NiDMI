#pragma once
/* COMPRESATURATOR (MESURES §426) — Airwindows' Compresaturator (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Compresaturator: a sine saturator whose overspill (what the clip cut off) feeds a running sum over a window
 * that wanders at random up to « Expansion » samples (shrinking fast on hard clips); that sum turns the drive
 * down — saturation becoming compression.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCompresaturator {
  enum { P_DRIVE, P_CLAMP, P_EXPAND, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][10992]; float pad[2], over[2]; int lastW[2]; int dCount; uint32_t seed[2]; bool init;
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
    const float clamp = s->p[P_CLAMP]; (void)clamp;
    const float expand = s->p[P_EXPAND]; (void)expand;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float inputgain = powf(10.0f, ((drive * 24.0f) - 12.0f) / 20.0f);
    float satComp = clamp * 2.0f;
    int widest = (int)(expand * expand * expand * 5000.0f); if (widest < 50) widest = 50;
    satComp += ((float)widest / 3000.0f) * satComp;
    if (!z.init) { z.lastW[0] = z.lastW[1] = 500; z.seed[0] = 0x9E3779B9u; z.seed[1] = 0x7F4A7C15u; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.dCount < 1 || z.dCount > 5000) z.dCount = 5000;
      float io[2] = {l, r};
      int target[2];
      for (int c = 0; c < 2; c++) {
        float v = io[c], temp = v;
        float vs = 1.0f + ((z.pad[c] / (float)z.lastW[c]) * satComp); if (vs < 1.0f) vs = 1.0f;
        const float tg = inputgain / vs;
        v *= tg; if (tg < 1.0f) temp *= tg;
        float br = fabsf(v);
        target[c] = widest;
        if (br < 0.01f) z.pad[c] *= 0.9999f;
        if (br > 1.57079633f) { br = 1.57079633f; target[c] = 8; }
        br = sinf(br);
        if (v > 0.0f) { z.over[c] = temp - br; v = br; }
        else if (v < 0.0f) { z.over[c] = -temp - br; v = -br; }
        io[c] = v;
      }
      for (int c = 0; c < 2; c++) z.d[c][z.dCount + 5000] = z.d[c][z.dCount] = z.over[c] * satComp;
      z.dCount--;
      for (int c = 0; c < 2; c++) {
        z.pad[c] += z.d[c][z.dCount];
        uint32_t x = z.seed[c]; x ^= x << 13; x ^= x >> 17; x ^= x << 5; z.seed[c] = x;
        const float randy = (float)x / 4294967295.0f;
        if ((float)target[c] * randy > (float)z.lastW[c]) z.lastW[c] += 1;
        else {
          z.pad[c] -= z.d[c][z.dCount + z.lastW[c]];
          if (target[c] < z.lastW[c]) {
            z.lastW[c] -= 1; if (z.lastW[c] < 2) z.lastW[c] = 2;
            z.pad[c] -= z.d[c][z.dCount + z.lastW[c]];
          }
        }
        if (z.lastW[c] > 5000) z.lastW[c] = 5000;
        if (z.pad[c] < 0.0f) z.pad[c] = 0.0f;
      }
      const float d0 = l, d1 = r;
      l = io[0]; r = io[1];
      if (output < 1.0f) { l *= output; r *= output; }
      if (dry_wet < 1.0f) { l = (l * dry_wet) + (d0 * (1.0f - dry_wet)); r = (r * dry_wet) + (d1 * (1.0f - dry_wet)); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
