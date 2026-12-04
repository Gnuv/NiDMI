#pragma once
/* XNOTCH (MESURES §422) — Airwindows' XNotch (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a notch in the manner of a retro sampler’s DSP, less glitchy than its siblings: a sine
 * saturation before each biquad, up to four more as « Nuke » rises, and one more at the end.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwXNotch {
  enum { P_GAIN, P_FREQ, P_NUKE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s[2][5][4];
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
  static inline float xdf1(float x, const float* c, float* s) {   // direct form 1: s = x1, x2, y1, y2
    const float o = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
    s[1] = s[0]; s[0] = x; s[3] = s[2];
    return o;
  }
  static inline float xhalf(float x) { return x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x); }
  static inline float xstage(float x, const float* c, float* s, float, float clipF, float, bool main) {
    if (!main) x *= clipF;
    const float o = xdf1(sinf(xhalf(x)), c, s);
    s[2] = o; return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float gain = s->p[P_GAIN]; (void)gain;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float nuke = s->p[P_NUKE]; (void)nuke;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float g = powf(gain + 0.5f, 4.0f);
    float c[5], th = 1.0f, clipF = 1.0f, comp = 1.0f;

    float f = powf(freq, 3.0f) * 20000.0f / (float)s->rate; if (f < 0.0003f) f = 0.0003f;
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / 0.7071f + K * K);
    clipF = 1.0f + nuke * nuke * nuke * 2.0f;
    c[0] = (1.0f + K * K) * norm; c[1] = 2.0f * (K * K - 1.0f) * norm; c[2] = c[0]; c[3] = c[1]; c[4] = (1.0f - K / 0.7071f + K * K) * norm;
    float aWet = 1.0f, bWet = 1.0f, cWet = 1.0f, dWet = nuke * 4.0f;
    if (dWet < 1.0f) { aWet = dWet; bWet = 0.0f; cWet = 0.0f; dWet = 0.0f; }
    else if (dWet < 2.0f) { bWet = dWet - 1.0f; cWet = 0.0f; dWet = 0.0f; }
    else if (dWet < 3.0f) { cWet = dWet - 2.0f; dWet = 0.0f; }
    else dWet -= 3.0f;
    const float wets[4] = {aWet, bWet, cWet, dWet};
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        const float dry = x[ch];
        float v = x[ch];
        if (g != 1.0f) v *= g;
        v = xstage(v, c, z.s[ch][0], th, clipF, comp, true);
        for (int k = 0; k < 4; k++) if (wets[k] > 0.0f)
          v = xstage(v, c, z.s[ch][k + 1], th, clipF, comp, false) * wets[k] + v * (1.0f - wets[k]);
        v = sinf(xhalf(v));
        if (dry_wet < 1.0f) v = dry * (1.0f - dry_wet) + v * dry_wet;
        x[ch] = v;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
