#pragma once
/* DENSITY2 (MESURES §426) — Airwindows' Density2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Density2: Density at two sample positions (the input and a half-sample interpolation), each through the sine
 * shaper (boosted or starved by « Densité »), their differences averaged through Airwindows' anti-alias
 * trick; a one-pole highpass before each.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDensity2 {
  enum { P_DENS, P_HIGHPASS, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float l1[2], l2[2], l3[2], iA[2], iB[2], ataA[2], ataB[2], lastDiff[2];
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
  static inline float densShape(float v, float density, float o) {
    float count = density, br;
    while (count > 1.0f) {
      br = fabsf(v) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
      br = sinf(br); v = v > 0.0f ? br : -br; count -= 1.0f;
    }
    br = fabsf(v) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
    br = density > 0.0f ? sinf(br) : 1.0f - cosf(br);
    return v > 0.0f ? (v * (1.0f - o)) + (br * o) : (v * (1.0f - o)) - (br * o);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dens = s->p[P_DENS]; (void)dens;
    const float highpass = s->p[P_HIGHPASS]; (void)highpass;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float density = (dens * 5.0f) - 1.0f;
    float o = fabsf(density); while (o > 1.0f) o -= 1.0f;
    density = density * fabsf(density);
    const float iirAmount = (highpass * highpass * highpass) / overallscale;
    constexpr float K = 0.915965594177219015f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float dry = v;
        float half = (v + z.l1[c] + ((-z.l2[c] + z.l3[c]) * 0.0414213562373095f)) / 2.0f;
        const float halfDry = half;
        z.l3[c] = z.l2[c]; z.l2[c] = z.l1[c]; z.l1[c] = v;
        z.iB[c] = (z.iB[c] * (1.0f - iirAmount)) + (half * iirAmount); half -= z.iB[c];
        half = densShape(half, density, o);
        float ata = half - halfDry;
        z.ataA[c] *= K; z.ataB[c] *= K; z.ataB[c] += ata; z.ataA[c] -= ata; ata = z.ataB[c];
        const float halfDiff = ata * K;
        z.iA[c] = (z.iA[c] * (1.0f - iirAmount)) + (v * iirAmount); v -= z.iA[c];
        v = densShape(v, density, o);
        ata = v - dry;
        z.ataA[c] *= K; z.ataB[c] *= K; z.ataA[c] += ata; z.ataB[c] -= ata; ata = z.ataA[c];
        const float diff = ata * K;
        v = dry + ((diff + halfDiff + z.lastDiff[c]) / 1.187f);
        z.lastDiff[c] = diff / 2.0f;
        v *= output;
        io[c] = (dry * (1.0f - dry_wet)) + (v * dry_wet);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
