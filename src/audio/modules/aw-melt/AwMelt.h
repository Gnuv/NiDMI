#pragma once
/* MELT (MESURES §426) — Airwindows' Melt (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Melt: a wobbling, smearing ensemble — thirty taps on prime multiples of a base delay, each crawling slowly
 * between its own bounds one step at a time, summed in alternating signs through a leaky, self-levelling
 * accumulator.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwMelt {
  enum { P_DEPTH, P_RANGE, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][32002]; float comb[2], scale[2]; int pos[31], step[31]; int stepCount, slowCount, gcount; bool init;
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
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float range = s->p[P_RANGE]; (void)range;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static const int PR[31] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97,
                               101, 103, 107, 109, 113, 117};
    const float rate = 1.0f / ((depth * depth) + 0.001f);
    const float depthB = (range * 139.5f) + 2.0f;
    const float depthA = depthB * (1.0f - depth);
    const float og = output * 0.05f;
    int minT[31], maxT[31];
    for (int k = 0; k < 31; k++) { minT[k] = (int)floorf(PR[k] * depthA); maxT[k] = (int)floorf(PR[k] * depthB); }
    if (!z.init) {
      for (int k = 0; k < 31; k++) { z.pos[k] = 1; z.step[k] = 1; }
      z.scale[0] = z.scale[1] = 0.999f; z.init = true;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gcount < 0 || z.gcount > 16000) z.gcount = 16000;
      z.d[0][z.gcount + 16000] = z.d[0][z.gcount] = l;
      z.d[1][z.gcount + 16000] = z.d[1][z.gcount] = r;
      if (z.slowCount > rate || z.slowCount < 0) {
        z.slowCount = 0;
        z.stepCount++;
        if (z.stepCount > 29 || z.stepCount < 0) z.stepCount = 0;
        const int s = z.stepCount;
        z.pos[s] += z.step[s];
        if (z.pos[s] < minT[s]) { z.pos[s] = minT[s]; z.step[s] = 1; }
        if (z.pos[s] > maxT[s]) { z.pos[s] = maxT[s]; z.step[s] = -1; }
      }
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float* d = z.d[c] + z.gcount;
        float& cb = z.comb[c];
        float& sf = z.scale[c];
        sf *= 0.9999f;
        sf += (100.0f - fabsf(cb)) * 0.000001f;
        for (int k = 29; k > 0; k -= 2) {
          cb *= sf;
          cb -= d[z.pos[k]];
          cb += d[z.pos[k - 1]];
        }
        float v = cb;
        if (og < 1.0f) v *= og;
        io[c] = dry_wet < 1.0f ? (io[c] * (1.0f - dry_wet)) + (v * dry_wet) : v;
      }
      z.gcount--;
      z.slowCount++;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
