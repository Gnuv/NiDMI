#pragma once
/* FOCUS (MESURES §426) — Airwindows' Focus (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Focus: a bandpass at 3.5 kHz (its width « Focus ») pulled out of the signal, boosted (up to 12 dB) and driven
 * through one of five saturations (Density, Drive, Spiral, Mojo, Dyno), then put back — the rest untouched.
 * Dyno below 1e-5 passes the sample (float would lose it in 1/x⁴).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFocus {
  enum { P_BOOST, P_FOCUS, P_MODE, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float fg[2][2];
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
  static inline float tdf2bp(float x, const float* k, float* s) {
    const float y = x * k[0] + s[0];
    s[0] = -(y * k[3]) + s[1];
    s[1] = (x * k[2]) - (y * k[4]);
    return y;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float boost = s->p[P_BOOST]; (void)boost;
    const float focus = s->p[P_FOCUS]; (void)focus;
    const float mode = s->p[P_MODE]; (void)mode;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float bst = powf(10.0f, boost / 20.0f);
    float f = 3515.775f / s->rate; if (f > 0.45f) f = 0.45f;
    const float q = powf(powf(focus, 3.0f) * 2.0f, 2.0f) + 0.0001f;
    const int md = (int)lrintf(mode);
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    float k[5]; k[0] = K / q * norm; k[1] = 0.0f; k[2] = -k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float v = tdf2bp(sinf(d), k, z.fg[c]);
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        v = asinf(v);
        const float ground = d - v;
        v *= bst;
        if (md == 0) { if (v > 1.5707963f) v = 1.5707963f; if (v < -1.5707963f) v = -1.5707963f; v = sinf(v); }
        else if (md == 1) { if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; const float a = fabsf(v) * 0.6f; v -= v * a * a; v *= 1.6f; }
        else if (md == 2) { if (v > 1.2533141373f) v = 1.2533141373f; if (v < -1.2533141373f) v = -1.2533141373f; const float a = fabsf(v); v = a == 0.0f ? 0.0f : sinf(v * a) / a; }
        else if (md == 3) { const float mj = powf(fabsf(v), 0.25f); if (mj > 0.0f) v = (sinf(v * mj * 1.5707963f) / mj) * 0.987654321f; }
        else { const float a = fabsf(v), dy = a * a * a * a; v = a > 1.0e-5f ? (sinf(v * dy) / dy) * 1.1654321f : v * 1.1654321f; }
        if (output != 1.0f) v *= output;
        v += ground;
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
