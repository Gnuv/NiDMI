#pragma once
/* CHROMEOXIDE (MESURES §424) — Airwindows' ChromeOxide (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the sound of chrome tape: highs pushed through a jittery, randomly interpolated delay and a
 * dense saturation, lows split off and saturated apart — intensity and bias.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChromeOxide {
  enum { P_INTENSITY, P_BIAS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2][4], hist[2][4]; bool flip; uint32_t seed;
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
    z.seed = 0x9E3779B9u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rnd(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) * (1.0f / 16777216.0f); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float intensity = s->p[P_INTENSITY]; (void)intensity;
    const float bias = s->p[P_BIAS]; (void)bias;
    float bs = bias / 1.31578947368421f;
    const float inten = 0.9f + intensity * intensity;
    const float iq = 1.0f - inten / (10.0f + bs * 4.0f);
    const float iirAmount = iq * iq / overallscale;
    float trebleGainTrim = 1.0f, indrive = 1.0f, bassGainTrim = 1.0f, glitch = 0.0f;
    const float densityA = inten * 80.0f + 1.0f;
    float noise = inten / (1.0f + bs);
    bs *= overallscale; noise *= overallscale;
    if (inten > 1.0f) { glitch = inten - 1.0f; indrive = inten * inten; bassGainTrim /= inten * inten; trebleGainTrim = (inten + 1.0f) / 2.0f; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      const int a = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        float v = x[c] * indrive;
        float bass = v;
        z.iir[c][a] = z.iir[c][a] * (1.0f - iirAmount) + v * iirAmount; v -= z.iir[c][a];
        bass -= v * (fabsf(v) * glitch) * (fabsf(v) * glitch);
        z.iir[c][2 + a] = z.iir[c][2 + a] * (1.0f - iirAmount) + bass * iirAmount; bass = z.iir[c][2 + a];
        float* h = z.hist[c];   // second, third, fourth, fifth
        const float randy = bs + rnd(z.seed) * noise;
        float br = v;
        if (randy >= 0.0f && randy < 1.0f) br = v * randy + h[0] * (1.0f - randy);
        else if (randy >= 1.0f && randy < 2.0f) br = h[0] * (randy - 1.0f) + h[1] * (2.0f - randy);
        else if (randy >= 2.0f && randy < 3.0f) br = h[1] * (randy - 2.0f) + h[2] * (3.0f - randy);
        else if (randy >= 3.0f && randy < 4.0f) br = h[2] * (randy - 3.0f) + h[3] * (4.0f - randy);
        h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = v;
        v = br;
        float b = fabsf(v) * densityA; if (b > 1.57079633f) b = 1.57079633f; b = sinf(b);
        v = v > 0.0f ? b / densityA : -b / densityA;
        x[c] = v * trebleGainTrim + bass * bassGainTrim;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
