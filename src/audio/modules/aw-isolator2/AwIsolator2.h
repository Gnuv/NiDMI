#pragma once
/* ISOLATOR2 (MESURES §426) — Airwindows' Isolator2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Isolator2: a steep lowpass of seven resonant stages (Freq, Reso), its lows (Low) and the highs it took away
 * (High) mixed back, all gliding across each block.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwIsolator2 {
  enum { P_FREQ, P_RESO, P_HIGH, P_LOW, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float qa[7][3]; float hiA, loA; float st[2][7][2]; bool init;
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
  // Upstream's lowpass biquad, as a state-variable filter: the same response, but stable while it glides
  // (upstream's direct form, coefficients swept from one block to the next, blows up on a jump with resonance).
  static inline void isoLow(float* q, float f, float res) {
    const float g = tanf(3.14159265f * f);
    q[0] = 1.0f / (1.0f + g * (g + 1.0f / res)); q[1] = g * q[0]; q[2] = g * q[1];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float reso = s->p[P_RESO]; (void)reso;
    const float high = s->p[P_HIGH]; (void)high;
    const float low = s->p[P_LOW]; (void)low;
    static const float RES[7] = {4.46570214f, 1.51387132f, 0.93979296f, 0.70710678f, 0.59051105f, 0.52972649f, 0.50316379f};
    float f = powf(freq, 2.0f * sqrtf(overallscale)) * 0.4999f; if (f < 0.0005f) f = 0.0005f;
    float rs = reso * reso;
    const float boost = rs + 1.0f;
    rs = 1.0f - rs;
    float qb[7][3];
    for (int k = 0; k < 7; k++) isoLow(qb[k], f, RES[k] * boost);
    const float hiB = high * rs, loB = low * rs;
    bool bypass = (freq == 1.0f) && !(hiB > 0.0f) && !(loB < 1.0f);
    if (!z.init) { memcpy(z.qa, qb, sizeof qb); z.hiA = hiB; z.loA = loB; z.init = true; }
    float qa[7][3]; memcpy(qa, z.qa, sizeof qa);
    const float hiA = z.hiA, loA = z.loA;
    memcpy(z.qa, qb, sizeof qb); z.hiA = hiB; z.loA = loB;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 7; k++) for (int j = 0; j < 2; j++)
      if (fabsf(z.st[c][k][j]) < 1e-30f) z.st[c][k][j] = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float tm = (float)(frames - 1 - i) / (float)frames;
      float q[7][3];
      for (int k = 0; k < 7; k++) for (int j = 0; j < 3; j++) q[k][j] = (qa[k][j] * tm) + (qb[k][j] * (1.0f - tm));
      const float hi = (hiA * tm) + (hiB * (1.0f - tm)), lo = (loA * tm) + (loB * (1.0f - tm));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = dry;
        for (int k = 0; k < 7; k++) {
          float* S = z.st[c][k];
          const float v3 = v - S[1];
          const float v1 = (q[k][0] * S[0]) + (q[k][1] * v3);
          const float v2 = S[1] + (q[k][1] * S[0]) + (q[k][2] * v3);
          S[0] = (2.0f * v1) - S[0]; S[1] = (2.0f * v2) - S[1];
          v = v2;
        }
        io[c] = bypass ? dry : (v * lo) + ((dry - v) * hi);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
