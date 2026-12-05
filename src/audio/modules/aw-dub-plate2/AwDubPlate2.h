#pragma once
/* DUBPLATE2 (MESURES §426) — Airwindows' DubPlate2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DubPlate2: a cutting-lathe chain — a sine input drive, Baxandall-style treble and bass shelves from two
 * interleaved Bessel biquads, an arcsine, the side highpassed and the mid kept off DC (sines of their lows taken
 * out), then two slew limiters per side.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubPlate2 {
  enum { P_INPUT, P_TREBLE, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float kh[5], kl[5]; float mh[2][2][2], ml[2][2][2]; float iA, iB, iC, iD; float sA[2], sB[2]; bool flip;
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
  static inline float bq2(const float* k, float* m, float x) {
    const float o = (x * k[0]) + m[0];
    m[0] = (x * k[1]) - (o * k[3]) + m[1];
    m[1] = (x * k[2]) - (o * k[4]);
    return o;
  }
  static inline void besCoef(float* k, float f) {
    if (f > 0.45f) f = 0.45f;
    const float q = 0.57735026919f, K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / q + K * K);
    k[0] = K * K * norm; k[1] = 2.0f * k[0]; k[2] = k[0]; k[3] = 2.0f * (K * K - 1.0f) * norm; k[4] = (1.0f - K / q + K * K) * norm;
  }
  static inline float sinew(float v, float& last, float th) {
    float t = v;
    const float sw = th * cosf(last * last);
    if (v - last > sw) t = last + sw;
    if (-(v - last) > sw) t = last - sw;
    last = t;
    if (last > 1.0f) last = 1.0f;
    if (last < -1.0f) last = -1.0f;
    return (v * 0.5f) + (last * 0.5f);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float bass = s->p[P_BASS]; (void)bass;
    const float inputGain = (input * 2.0f) * (input * 2.0f);
    const float trebleGain = (treble * 2.0f) * (treble * 2.0f);
    besCoef(z.kh, ((2000.0f * trebleGain) + 200.0f) / s->rate);
    const float bassGain = (bass * 2.0f) * (bass * 2.0f);
    const float bf = ((1.0f - bass) * 2.0f) * ((1.0f - bass) * 2.0f);
    besCoef(z.kl, ((2000.0f * bf) + 200.0f) / s->rate);
    const float iirSide = 0.01862f / overallscale, iirMid = 0.01102f / overallscale;
    const float thA = 0.1442f / overallscale, thB = 0.0274f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const int f = z.flip ? 0 : 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c] * inputGain;
        if (v > 1.57079633f) v = 1.57079633f;
        if (v < -1.57079633f) v = -1.57079633f;
        v = sinf(v);
        const float tr = (v - bq2(z.kh, z.mh[f][c], v)) * trebleGain;
        const float bs = bq2(z.kl, z.ml[f][c], v) * bassGain;
        v = tr + bs;
        if (v > 0.99999f) v = 0.99999f;
        if (v < -0.99999f) v = -0.99999f;
        io[c] = asinf(v);
      }
      float mid = io[0] + io[1], side = io[0] - io[1], temp = side, corr;
      if (z.flip) { z.iA = (z.iA * (1.0f - iirSide)) + (temp * iirSide); temp -= z.iA; corr = z.iA; }
      else { z.iB = (z.iB * (1.0f - iirSide)) + (temp * iirSide); temp -= z.iB; corr = z.iB; }
      z.iC = (z.iC * (1.0f - iirSide)) + (temp * iirSide); corr += z.iC * 0.162f;
      side -= sinf(corr);
      z.iD = (z.iD * (1.0f - iirMid)) + (mid * iirMid);
      mid -= sinf(z.iD);
      l = (mid + side) / 2.0f; r = (mid - side) / 2.0f;
      l = sinew(sinew(l, z.sA[0], thA), z.sB[0], thB);
      r = sinew(sinew(r, z.sA[1], thA), z.sB[1], thB);
      z.flip = !z.flip;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
