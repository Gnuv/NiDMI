#pragma once
/* STEREOCHORUS (MESURES §426) — Airwindows' StereoChorus (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: StereoChorus: one swept tap per side, the two sweeps out of phase (π/2.7 and π), an « air » brightener before;
 * above 88.2 kHz it runs undersampled and interpolates back, as the original. Its delay line is 4 096 samples of
 * float (the original: 32 760 of 24-bit integers; the deepest tap reaches ~2 950).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwStereoChorus {
  enum { P_SPEED, P_DEPTH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][8200]; float sw[2]; int gc, cyc; float ap[2], ae[2], ao[2]; float ref[2][5]; bool flip, init;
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
  static inline float airBright(float v, float& prev, float& even, float& odd, bool flip) {
    float af = prev - v;
    if (flip) { even += af; odd -= af; af = even; } else { odd += af; even -= af; af = odd; }
    odd = (odd - ((odd - even) / 256.0f)) / 1.0001f;
    even = (even - ((even - odd) / 256.0f)) / 1.0001f;
    prev = v;
    return af;
  }
  static inline float tapRead(const float* p, int k, float fl) {
    return (p[k] * (1.0f - fl)) + p[k + 1] + (p[k + 2] * fl) - (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float depth = s->p[P_DEPTH]; (void)depth;
    int cycEnd = (int)floorf(overallscale); if (cycEnd < 1) cycEnd = 1; if (cycEnd > 4) cycEnd = 4;
    if (z.cyc > cycEnd - 1) z.cyc = cycEnd - 1;
    const float spd = powf(0.32f + (speed / 6.0f), 10.0f);
    const float dep = (depth / 60.0f) / spd;
    if (!z.init) { z.sw[0] = 3.14159265f / 2.7f; z.sw[1] = 3.14159265f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.cyc++;
      if (z.cyc == cycEnd) {
        float io[2] = {l, r};
        for (int c = 0; c < 2; c++) io[c] += airBright(io[c], z.ap[c], z.ae[c], z.ao[c], z.flip);
        z.flip = !z.flip;
        if (z.gc < 1 || z.gc > 4096) z.gc = 4096;
        for (int c = 0; c < 2; c++) {
          z.d[c][z.gc + 4096] = z.d[c][z.gc] = io[c];
          float off = dep + (dep * sinf(z.sw[c])); if (off > 4093.0f) off = 4093.0f;
          io[c] = tapRead(z.d[c], z.gc + (int)floorf(off), off - floorf(off)) * 0.5f;
          z.sw[c] += spd; if (z.sw[c] > 6.2831853f) z.sw[c] -= 6.2831853f;
        }
        z.gc--;
        for (int c = 0; c < 2; c++) {
          float* f = z.ref[c]; const float v = io[c];
          if (cycEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v) / 2.0f; f[4] = v; }
          if (cycEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v) / 3.0f; f[1] = (f[0] + v + v) / 3.0f; f[3] = v; }
          if (cycEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v) / 2.0f; f[2] = v; }
          if (cycEnd == 1) f[0] = v;
        }
        z.cyc = 0;
      }
      l = z.ref[0][z.cyc]; r = z.ref[1][z.cyc];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
