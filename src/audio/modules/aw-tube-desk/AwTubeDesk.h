#pragma once
/* TUBEDESK (MESURES §426) — Airwindows' TubeDesk (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: TubeDesk: the tube colour of a desk — a level-dependent sine shaper (an envelope over 549 samples at 44.1 kHz), a slew clip and a
 * soft clip. No control upstream: a Mélange added.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTubeDesk {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][4902]; int gc; float ctl[2], last[2], lastOut[2], lastSlew[2];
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
  // TubeDesk / TransDesk, one channel: a slow envelope (a running mean of |x| over the window) thins or thickens a
  // sine shaper, a slew clip rebuilds the signal through a leaky integrator, then a sine soft clip at « gain ».
  static inline float deskChan(float v, float* d, int gc, int half, int win, float intensity, float& ctl, float& last,
                               float& lastOut, float& lastSlew, float slewgain, float prevslew, float balA, float balB, float gain) {
    const float dry = v;
    d[gc + half] = d[gc] = fabsf(v) * intensity;
    ctl += d[gc] / win; ctl -= d[gc + win] / win; ctl -= 0.000001f;
    float clamp = 1.0f;
    if (ctl < 0.0f) ctl = 0.0f;
    if (ctl > 1.0f) { clamp -= ctl - 1.0f; ctl = 1.0f; }
    if (clamp < 0.5f) clamp = 0.5f;
    const float thick = ((1.0f - ctl) * 2.0f) - 1.0f, o = fabsf(thick);
    float br = fabsf(v); if (br > 1.57079633f) br = 1.57079633f;
    br = thick > 0.0f ? sinf(br) : 1.0f - cosf(br);
    v = v > 0.0f ? (v * (1.0f - o)) + (br * o) : (v * (1.0f - o)) - (br * o);
    v *= clamp;
    float slew = v - last; last = v;
    br = fabsf(slew * slewgain); br = br > 1.57079633f ? 1.0f : sinf(br);
    slew = slew > 0.0f ? br / slewgain : -(br / slewgain);
    v = (lastOut * balA) + (last * balB) + slew;
    lastOut = v;
    float comb = fabsf(dry * last); if (comb > 1.0f) comb = 1.0f;
    v -= lastSlew * comb * prevslew;
    lastSlew = slew;
    v *= gain;
    br = fabsf(v); br = br > 1.57079633f ? 1.0f : sinf(br);
    v = v > 0.0f ? br : -br;
    return v / gain;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int win = (int)(549.0 * overallscale); if (win < 1) win = 1; if (win > 2440) win = 2440;
    const float slewgain = 0.128 * overallscale, prevslew = 0.105 * overallscale;
    const float balB = 0.0001f / overallscale, balA = 1.0f - balB;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gc < 0 || z.gc > 2450) z.gc = 2450;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float v = deskChan(io[c], z.d[c], z.gc, 2450, win, 0.4384938, z.ctl[c], z.last[c], z.lastOut[c], z.lastSlew[c],
                                 slewgain, prevslew, balA, balB, 0.5);
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (io[c] * (1.0f - dry_wet)) : v;
      }
      z.gc--;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
