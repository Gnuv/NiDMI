#pragma once
/* ZNOTCH2 (MESURES §421) — Airwindows' ZNotch2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the notch of an E-mu e6400 Ultra as Airwindows hears it — a phaser when it moves: up to
 * four clipped biquads (« Pôles »), an input drive that pushes them, a soft clip between two ultrasonic filters.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwZNotch2 {
  enum { P_INPUT, P_FREQ, P_OUTPUT, P_POLES, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ca[5], cb[5]; float st[2][4][2]; float fs[2][2][2]; float iir[2]; float inA, inB, outA, outB, wetA, wetB;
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
    z.inA = z.inB = 0.1f; z.outA = z.outB = 1.0f; z.wetA = z.wetB = 0.5f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float zclamp(float x) { return x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x); }
  static inline float zstage(float x, const float* c, float* s) {   // a biquad whose output is clipped, as the Emu's
    const float o = zclamp(x * c[0] + s[0]);
    s[0] = x * c[1] - o * c[3] + s[1];
    s[1] = x * c[2] - o * c[4];
    return o;
  }
  static inline float zfix(float x, const float* c, float* s) {
    const float o = x * c[0] + s[0];
    s[0] = x * c[1] - o * c[3] + s[1];
    s[1] = x * c[2] - o * c[4];
    return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float poles = s->p[P_POLES]; (void)poles;
    float K, norm, nb[5];

    const float freqN = powf(freq, 3.0f) * 4700.0f / (float)s->rate + 0.0009963f;
    const float clip = 0.91f - (1.0f - freq) * 0.15f;
    const float reso = 0.618033988749894848f;
    K = tanf(3.14159265f * freqN); norm = 1.0f / (1.0f + K / reso + K * K);
    nb[0] = (1.0f + K * K) * norm; nb[1] = 2.0f * (K * K - 1.0f) * norm; nb[2] = nb[0];
    nb[3] = nb[1]; nb[4] = (1.0f - K / reso + K * K) * norm;
    for (int k = 0; k < 5; k++) { z.ca[k] = z.cb[k]; z.cb[k] = nb[k]; }
    z.inA = z.inB; z.inB = input * 10.0f; z.inB *= z.inB; z.inB *= z.inB;
    z.outA = z.outB; z.outB = output * 10.0f;
    z.wetA = z.wetB; z.wetB = poles * poles;
    const float iirAmount = 0.00069f / overallscale;
    float fc[5];
    K = tanf(3.14159265f * 15500.0f / (float)s->rate);
    norm = 1.0f / (1.0f + K / 0.935f + K * K);
    fc[0] = K * K * norm; fc[1] = 2.0f * fc[0]; fc[2] = fc[0];
    fc[3] = 2.0f * (K * K - 1.0f) * norm; fc[4] = (1.0f - K / 0.935f + K * K) * norm;
    const float trim = 0.1f + 3.712f * freqN;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)(frames - 1 - i) / (float)frames;
      float c[5];
      for (int k = 0; k < 5; k++) c[k] = z.ca[k] * t + z.cb[k] * (1.0f - t);
      const float inTrim = z.inA * t + z.inB * (1.0f - t);
      const float outTrim = z.outA * t + z.outB * (1.0f - t);
      const float wet = z.wetA * t + z.wetB * (1.0f - t);
      float aWet = 1.0f, bWet = 1.0f, cWet = 1.0f, dWet = wet * 4.0f;
      if (dWet < 1.0f) { aWet = dWet; bWet = 0.0f; cWet = 0.0f; dWet = 0.0f; }
      else if (dWet < 2.0f) { bWet = dWet - 1.0f; cWet = 0.0f; dWet = 0.0f; }
      else if (dWet < 3.0f) { cWet = dWet - 2.0f; dWet = 0.0f; }
      else dWet -= 3.0f;
      const float wets[3] = {bWet, cWet, dWet};
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        const float overall = x[ch];
        float v = x[ch];
        if (inTrim != 1.0f) v *= inTrim;
        v = zclamp(v) * trim / clip;
        v = zstage(v, c, z.st[ch][0]);
        float dry = v;
        for (int k = 0; k < 3; k++) if (wets[k] > 0.0f) {
          v /= clip;
          const float o = zstage(v, c, z.st[ch][k + 1]);
          dry = v = o * wets[k] + dry * (1.0f - wets[k]);
        }
        v /= clip;
        z.iir[ch] = z.iir[ch] * (1.0f - iirAmount) + v * iirAmount;
        v -= z.iir[ch];
        v = zclamp(zfix(v, fc, z.fs[ch][0]));
        v -= v * v * v * v * v * 0.1768f;
        v = zfix(v, fc, z.fs[ch][1]);
        if (outTrim != 1.0f) v *= outTrim;
        if (aWet != 1.0f) v = v * aWet + overall * (1.0f - aWet);
        x[ch] = v;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
