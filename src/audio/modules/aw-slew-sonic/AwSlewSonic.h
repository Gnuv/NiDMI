#pragma once
/* SLEWSONIC (MESURES §422) — Airwindows' SlewSonic (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: SlewOnly behind a tenth-order ultrasonic low-pass: it solos the brightness — « Éclat » adds
 * up to three slew stages, « Coupure » sets where the ultrasonics are muted.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSlewSonic {
  enum { P_MUTE, P_BRIGHT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s[4][2][4]; float last[3][2];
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
  static inline float sdf1(float x, const float* c, float* s) {
    const float o = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
    s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = o;
    return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float mute = s->p[P_MUTE]; (void)mute;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    const float trim = 2.302585093f;
    float f = mute * 1000.0f / (float)s->rate; if (f > 0.499f) f = 0.499f;
    const float qs[4] = {2.24697960f, 0.80193774f, 0.55495813f, 0.5f};
    float c[4][5];
    const float K = tanf(3.14159265f * f);
    for (int k = 0; k < 4; k++) {
      const float norm = 1.0f / (1.0f + K / qs[k] + K * K);
      c[k][0] = K * K * norm; c[k][1] = 2.0f * c[k][0]; c[k][2] = c[k][0];
      c[k][3] = 2.0f * (K * K - 1.0f) * norm; c[k][4] = (1.0f - K / qs[k] + K * K) * norm;
    }
    float aWet = 0.0f, bWet = 0.0f, cWet = bright * 3.0f;
    if (cWet < 1.0f) { aWet = cWet; cWet = 0.0f; }
    else if (cWet < 2.0f) { bWet = cWet - 1.0f; aWet = 1.0f; cWet = 0.0f; }
    else { cWet -= 2.0f; bWet = aWet = 1.0f; }
    const float wets[3] = {aWet, bWet, cWet};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        float v = x[ch], prev = x[ch], stage[3] = {0.0f, 0.0f, 0.0f};
        for (int k = 0; k < 3; k++) if (wets[k] > 0.0f) {
          const float y = sdf1(v, c[k], z.s[k][ch]);
          const float o = (y - z.last[k][ch]) * trim;
          z.last[k][ch] = y;
          v = stage[k] = o * wets[k] + prev * (1.0f - wets[k]);
          prev = v;
        }
        if (aWet > 0.0f) v = sdf1(v, c[3], z.s[3][ch]) * aWet + v * (1.0f - aWet);
        x[ch] = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
