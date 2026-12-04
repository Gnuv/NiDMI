#pragma once
/* BAXANDALL (MESURES §426) — Airwindows' Baxandall (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Baxandall: the classic treble and bass shelving (±15 dB) from two lowpass biquads — the treble the input minus
 * one, the bass the other —, each interleaved (two filters taking turns), their corner moving with their gain;
 * a sine before, an arcsine after. Gains and corners glide: jumped, the interleaved biquads overshot.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBaxandall {
  enum { P_TREBLE, P_BASS, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float tr[2][2][2], bs[2][2][2]; bool flip; float tgS, bgS, tfS, bfS; bool init;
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
  static inline float tdf2s(float x, const float* k, float* s) {
    const float y = x * k[0] + s[0];
    s[0] = x * k[1] - y * k[3] + s[1];
    s[1] = x * k[2] - y * k[4];
    return y;
  }
  static inline void lpCoef(float* k, float f, float q) {
    const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0];
    k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float bass = s->p[P_BASS]; (void)bass;
    const float output = s->p[P_OUTPUT]; (void)output;
    float tg = powf(10.0f, treble / 20.0f), bg = powf(10.0f, bass / 20.0f);
    float tf = (4410.0f * tg) / s->rate; if (tf > 0.45f) tf = 0.45f;
    float bf = (8820.0f / bg) / s->rate; if (bf > 0.45f) bf = 0.45f;
    if (!z.init) { z.tgS = tg; z.bgS = bg; z.tfS = tf; z.bfS = bf; z.init = true; }
    tf = tf > z.tfS * 1.1f ? z.tfS * 1.1f : (tf < z.tfS / 1.1f ? z.tfS / 1.1f : tf); z.tfS = tf;
    bf = bf > z.bfS * 1.1f ? z.bfS * 1.1f : (bf < z.bfS / 1.1f ? z.bfS / 1.1f : bf); z.bfS = bf;
    const float tg0 = z.tgS, bg0 = z.bgS; z.tgS = tg; z.bgS = bg;
    float tk[5], bk[5]; lpCoef(tk, tf, 0.4f); lpCoef(bk, bf, 0.2f);
    const float outG = powf(10.0f, output / 20.0f);
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      const float tgain = (tg0 * t) + (tg * (1.0f - t)), bgain = (bg0 * t) + (bg * (1.0f - t));
      const int w = z.flip ? 0 : 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        if (outG != 1.0f) v *= outG;
        v = sinf(v);
        const float ts = v - tdf2s(v, tk, z.tr[w][c]);
        const float bs = tdf2s(v, bk, z.bs[w][c]);
        v = (bs * bgain) + (ts * tgain);
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        io[c] = asinf(v);
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
