#pragma once
/* AIR2 (MESURES §426) — Airwindows' Air2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Air2: three air bands made by alternating sample differences — Hiss at the top, Glitter on a triplet, Air
 * an octave down — through a sine (Silk), added to the dry signal.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAir2 {
  enum { P_HISS, P_GLITTER, P_AIR, P_SILK, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hC[2][3]; float tri[2][5]; float aA[2][3], aB[2][3]; float refs[2][9]; bool flop, flipA, flipB; int count, cycle;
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
  static inline float airPair(float* p, float in, bool even, float amt, float q) {
    // p: previous input, even, odd — the alternating difference that lives at half the rate
    float f = p[0] - in;
    if (even) { p[1] += f; p[2] -= f; f = p[1] * amt; } else { p[2] += f; p[1] -= f; f = p[2] * amt; }
    p[2] = (p[2] - ((p[2] - p[1]) / 256.0f)) / q;
    p[1] = (p[1] - ((p[1] - p[2]) / 256.0f)) / q;
    p[0] = in;
    return f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float hiss = s->p[P_HISS]; (void)hiss;
    const float glitter = s->p[P_GLITTER]; (void)glitter;
    const float air = s->p[P_AIR]; (void)air;
    const float silk = s->p[P_SILK]; (void)silk;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    float hiI = (hiss * 2.0f) - 1.0f, trI = (glitter * 2.0f) - 1.0f, airI = (air * 2.0f) - 1.0f;
    if (hiI < 0.0f) hiI *= 0.57525f; if (trI < 0.0f) trI *= 0.71325f; if (airI < 0.0f) airI *= 0.5712f;
    hiI = -(hiI * hiI * hiI); trI = -(trI * trI * trI); airI = -(airI * airI * airI);
    const float hiQ = 1.5f + fabsf(hiI * 0.5f), trQ = 1.5f + fabsf(trI * 0.5f), airQ = 1.5f + fabsf(airI * 0.5f);
    const float intensity = (silk * silk * silk * 4.0f) + 0.0001f;
    const float postsine = 0.8414709848f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      z.cycle++;
      if (z.cycle == cycleEnd) {
        float corr[2] = {0.0f, 0.0f};
        if (fabsf(hiI) > 0.0001f) {
          for (int c = 0; c < 2; c++) corr[c] += airPair(z.hC[c], io[c], z.flop, hiI, hiQ);
          z.flop = !z.flop;
        }
        if (fabsf(trI) > 0.0001f) {
          if (z.count < 1 || z.count > 3) z.count = 1;
          for (int c = 0; c < 2; c++) {
            float* T = z.tri[c];   // A B C, prev, mid
            float f = T[3] - io[c];
            const int a = z.count - 1, b = (z.count + 1) % 3;
            T[a] += f; T[b] -= f; f = T[a] * trI;
            T[3] = T[4]; T[4] = io[c];
            T[0] /= trQ; T[1] /= trQ; T[2] /= trQ;
            corr[c] += f;
          }
          z.count++;
        }
        if (fabsf(airI) > 0.0001f) {
          if (z.flop) { for (int c = 0; c < 2; c++) corr[c] += airPair(z.aA[c], io[c], z.flipA, airI, airQ); z.flipA = !z.flipA; }
          else { for (int c = 0; c < 2; c++) corr[c] += airPair(z.aB[c], io[c], z.flipB, airI, airQ); z.flipB = !z.flipB; }
        }
        for (int c = 0; c < 2; c++) {
          float k = corr[c] * intensity - 1.0f;
          float br = fabsf(k); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
          k = k > 0.0f ? br : -br;
          k = (k + postsine) / intensity;
          const float v = k * 4.0f * dry_wet;
          float* R = z.refs[c];
          if (cycleEnd == 4) { R[0] = R[4]; R[2] = (R[0] + v) / 2; R[1] = (R[0] + R[2]) / 2; R[3] = (R[2] + v) / 2; R[4] = v; }
          if (cycleEnd == 3) { R[0] = R[3]; R[2] = (R[0] + R[0] + v) / 3; R[1] = (R[0] + v + v) / 3; R[3] = v; }
          if (cycleEnd == 2) { R[0] = R[2]; R[1] = (R[0] + v) / 2; R[2] = v; }
          if (cycleEnd == 1) R[0] = v;
        }
        z.cycle = 0;
      }
      for (int c = 0; c < 2; c++) {
        float* R = z.refs[c];
        float v = R[z.cycle];
        if (cycleEnd >= 4) { R[8] = v; v = (v + R[7]) * 0.5f; R[7] = R[8]; }
        if (cycleEnd >= 3) { R[8] = v; v = (v + R[6]) * 0.5f; R[6] = R[8]; }
        if (cycleEnd >= 2) { R[8] = v; v = (v + R[5]) * 0.5f; R[5] = R[8]; }
        io[c] += v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
