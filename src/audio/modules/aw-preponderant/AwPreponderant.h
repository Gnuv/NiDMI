#pragma once
/* PREPONDERANT (MESURES §424) — Airwindows' Preponderant (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: three resonant bandpasses whose balance chases itself: whichever band is loudest is turned
 * down, the others up — a self-leveling, singing resonance.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPreponderant {
  enum { P_NARROW, P_MEDIUM, P_WIDE, P_RESO, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float st[2][3][2], bal[2][3], track[2][3], quick[2], rs, fs[3]; bool primed;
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
    for (int c = 0; c < 2; c++) { for (int k = 0; k < 3; k++) z.bal[c][k] = 1.0f; z.quick[c] = 0.0001f; }
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float narrow = s->p[P_NARROW]; (void)narrow;
    const float medium = s->p[P_MEDIUM]; (void)medium;
    const float wide = s->p[P_WIDE]; (void)wide;
    const float reso = s->p[P_RESO]; (void)reso;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float chase = 0.00005f / overallscale;
    const float ex = 3.0f * powf(overallscale, 1.0f / 3.0f);
    const float target[3] = {narrow, medium, wide};
    if (!z.primed) { z.rs = reso; for (int k = 0; k < 3; k++) z.fs[k] = target[k]; z.primed = true; }
    z.rs += (reso - z.rs) * 0.125f;
    for (int k = 0; k < 3; k++) z.fs[k] += (target[k] - z.fs[k]) * 0.125f;
    const float* fr = z.fs;
    const float q0 = z.rs * z.rs * z.rs * 8.0f + 0.33f;
    const float qs[3] = {q0, q0 / 2.0f, q0 / 4.0f};
    const float volumeCompensation = sqrtf(q0);
    float bc[3][3];   // a0, b1, b2 of each bandpass (a2 = −a0)
    for (int k = 0; k < 3; k++) {
      float f = powf(fr[k], ex) * 0.42f; if (f < 0.0001f) f = 0.0001f;
      const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / qs[k] + K * K);
      bc[k][0] = K / qs[k] * norm; bc[k][1] = 2.0f * (K * K - 1.0f) * norm; bc[k][2] = (1.0f - K / qs[k] + K * K) * norm;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float band[3];
        for (int k = 0; k < 3; k++) {
          float* s2 = z.st[c][k];
          const float t = x[c] * bc[k][0] + s2[0];
          s2[0] = -(t * bc[k][1]) + s2[1];
          s2[1] = -x[c] * bc[k][0] - t * bc[k][2];
          band[k] = t;
        }
        float* bal = z.bal[c]; float* tr = z.track[c]; float& qk = z.quick[c];
        for (int k = 0; k < 3; k++) { bal[k] = bal[k] < 0.00125f ? 0.00125f : (bal[k] > 1.0f ? 1.0f : bal[k]); band[k] *= bal[k]; }
        for (int k = 0; k < 3; k++) { if (tr[k] < fabsf(band[k])) tr[k] = fabsf(band[k]); if (tr[k] > qk) tr[k] -= qk; }
        float disparity = fabsf(tr[0] - tr[1]);
        if (disparity < fabsf(tr[0] - tr[2])) disparity = fabsf(tr[0] - tr[2]);
        if (disparity < fabsf(tr[1] - tr[2])) disparity = fabsf(tr[1] - tr[2]);
        qk *= 1.0f - chase; qk += (1.0f + disparity) * 0.0001f * chase;
        if (tr[0] > tr[1]) { bal[0] -= qk; bal[1] += qk; } else { bal[0] += qk; bal[1] -= qk; }
        if (tr[1] > tr[2]) { bal[1] -= qk; bal[2] += qk; } else { bal[1] += qk; bal[2] -= qk; }
        if (tr[2] > tr[0]) { bal[2] -= qk; bal[0] += qk; } else { bal[2] += qk; bal[0] -= qk; }
        for (int k = 0; k < 3; k++) { if (bal[k] > 0.618033988749894848f) bal[k] -= qk * 0.001f; else bal[k] += qk * 0.001f; }
        x[c] = (band[0] + band[1] + band[2]) * volumeCompensation;
      }
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
