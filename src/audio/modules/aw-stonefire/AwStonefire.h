#pragma once
/* STONEFIRE (MESURES §426) — Airwindows' Stonefire (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Stonefire: a three-band tone control with no filters — « Air » the treble a slew predictor splits off,
 * « Stone » the bass a Kalman-like predictor splits off (« Range » how low), « Fire » the mids in between;
 * each gain from 0 to 2, glided across the block.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwStonefire {
  enum { P_AIR, P_FIRE, P_STONE, P_RANGE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float air[2][16], kal[2][11], tA, tB, mA, mB, bA, bB; bool init;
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
  // Stonefire's three bands, one channel: « air » (a slew predictor) splits the treble off, a Kalman-like
  // predictor splits the bass off the rest; a[16] and k[11] are the channel's state.
  static inline void stoneChan(float d, float* a, float* k, float kalman, float os, float& bass, float& mid, float& treble) {
    enum { pA1, pS1, aS1, a2S1, pA2, pS2, aS2, a2S2, pA3, pS3, aS3, pA4, pS4, gnd, oA, gA };
    a[pS4] = a[pA4] - a[pA3]; a[pS3] = a[pA3] - a[pA2];
    a[pS2] = a[pA2] - a[pA1]; a[pS1] = a[pA1] - d;
    a[aS3] = a[pS4] - a[pS3]; a[aS2] = a[pS3] - a[pS2]; a[aS1] = a[pS2] - a[pS1];
    a[a2S2] = a[aS3] - a[aS2]; a[a2S1] = a[aS2] - a[aS1];
    a[oA] = -(a[pA1] + a[pS3] + a[a2S2] - ((a[a2S2] + a[a2S1]) * 0.5f));
    a[gA] *= 0.5f; a[gA] += fabsf(d - a[oA]) * 0.5f;
    const float gMax = 0.3f * sqrtf(os); if (a[gA] > gMax) a[gA] = gMax;
    a[pA4] = a[pA3]; a[pA3] = a[pA2]; a[pA2] = a[pA1]; a[pA1] = (a[gA] * a[oA]) + d;
    float m = d - ((a[oA] * 0.5f) + (d * (0.457f - (0.017f * os))));
    const float t0 = (m + a[gnd]) * 0.5f; a[gnd] = m; m = t0;
    treble = d - m;
    enum { sm1, sl1, as1, sm2, sl2, as2, sm3, sl3, as3, kG, kO };
    const float temp = m * (1.0f - kalman) * 0.777f;
    const float x = temp * (1.0f - kalman);
    k[sl3] += k[sm3] - k[sm2]; k[sl3] *= 0.5f;
    k[sl2] += k[sm2] - k[sm1]; k[sl2] *= 0.5f;
    k[sl1] += k[sm1] - x; k[sl1] *= 0.5f;
    k[as2] += k[sl3] - k[sl2]; k[as2] *= 0.5f;
    k[as1] += k[sl2] - k[sl1]; k[as1] *= 0.5f;
    k[as3] += (k[as2] - k[as1]); k[as3] *= 0.5f;
    k[kO] += k[sm1] + k[sl2] + k[as3]; k[kO] *= 0.5f;
    k[kG] += fabsf(temp - k[kO]) * kalman * 8.0f; k[kG] *= 0.5f;
    if (k[kG] > kalman * 0.5f) k[kG] = kalman * 0.5f;
    k[kO] += (temp * (1.0f - (0.68f + (kalman * 0.157f))));
    k[sm3] = k[sm2]; k[sm2] = k[sm1];
    k[sm1] = (k[kG] * k[kO]) + ((1.0f - k[kG]) * temp);
    if (k[sm1] > 1.0f) k[sm1] = 1.0f; if (k[sm1] < -1.0f) k[sm1] = -1.0f;
    bass = k[kO] * 0.777f;
    mid = m - bass;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float air = s->p[P_AIR]; (void)air;
    const float fire = s->p[P_FIRE]; (void)fire;
    const float stone = s->p[P_STONE]; (void)stone;
    const float range = s->p[P_RANGE]; (void)range;
    z.tA = z.tB; z.tB = air * 2.0f; z.mA = z.mB; z.mB = fire * 2.0f; z.bA = z.bB; z.bB = stone * 2.0f;
    if (!z.init) { z.tA = z.tB; z.mA = z.mB; z.bA = z.bB; z.init = true; }
    const float kalman = 1.0f - (range * range), tExp = 3.0f + sqrtf(overallscale);
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      float tg = (z.tA * t) + (z.tB * (1.0f - t)), mg = (z.mA * t) + (z.mB * (1.0f - t)), bg = (z.bA * t) + (z.bB * (1.0f - t));
      if (tg > 1.0f) tg = powf(tg, tExp); else if (tg < 1.0f) tg = 1.0f - ((1.0f - tg) * (1.0f - tg));
      if (mg > 1.0f) mg *= mg; else if (mg < 1.0f) mg = 1.0f - ((1.0f - mg) * (1.0f - mg));
      if (bg > 1.0f) bg *= bg; else if (bg < 1.0f) bg = 1.0f - ((1.0f - bg) * (1.0f - bg));
      float b0, m0, t0;
      stoneChan(l, z.air[0], z.kal[0], kalman, overallscale, b0, m0, t0); l = (b0 * bg) + (m0 * mg) + (t0 * tg);
      stoneChan(r, z.air[1], z.kal[1], kalman, overallscale, b0, m0, t0); r = (b0 * bg) + (m0 * mg) + (t0 * tg);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
