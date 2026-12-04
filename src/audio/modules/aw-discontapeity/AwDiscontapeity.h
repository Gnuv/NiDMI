#pragma once
/* DISCONTAPEITY (MESURES §420) — Airwindows' Discontapeity (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the discontinuity of air at loud levels — a delay whose length follows the level (a
 * Doppler of the loud parts), then a tape saturation. One knob, « Plus ».
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDiscontapeity {
  enum { P_MORE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[2][261]; float pos[2]; int x[2];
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
    z.x[0] = z.x[1] = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float tapeSat(float x) {   // Airwindows' TapeHack: a Taylor series of sin, clamped where it turns back
    if (x > 2.305929007734908f) x = 2.305929007734908f; if (x < -2.305929007734908f) x = -2.305929007734908f;
    const float a2 = x * x;
    float e = x * a2; x -= e / 6.0f;
    e *= a2; x += e / 69.0f;
    e *= a2; x -= e / 2530.08f;
    e *= a2; x += e / 224985.6f;
    e *= a2; x -= e / 9979200.0f;
    return x;
  }
  static inline float side(float v, float* b, float& pos, int& x, float disc, float hack) {
    constexpr int N = 256;
    v *= disc;
    b[x] = v; pos *= 0.5f; pos += fabsf(v * (v * 0.25f - 0.5f) * 0.5f);
    if (pos > 1.0f) pos = 1.0f;
    int d = (int)floorf(pos * N);
    const float fr = pos * N - d;
    int k = x - d; while (k < 0) k += N;
    v = b[k] * (1.0f - fr);
    k = x - d - 1; while (k < 0) k += N;
    v += b[k] * fr;
    x++; if (x < 0 || x >= N) x = 0;
    v /= disc;
    return tapeSat(v * hack) * 0.9239f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float more = s->p[P_MORE]; (void)more;
    float disc = powf(more * 0.42f, 3.0f) * overallscale; if (disc < 0.00001f) disc = 0.00001f;
    const float hack = more * 1.4152481f + 1.2f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = side(l, z.buf[0], z.pos[0], z.x[0], disc, hack);
      r = side(r, z.buf[1], z.pos[1], z.x[1], disc, hack);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
