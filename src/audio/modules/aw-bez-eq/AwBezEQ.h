#pragma once
/* BEZEQ (MESURES §426) — Airwindows' BezEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BezEQ: a three-band EQ whose splits are undersampled Bezier reconstructions — a coarse one under the
 * treble, a coarser one under the mids.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBezEQ {
  enum { P_TREBLE, P_TREBLE_X, P_MID, P_BASS_X, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pa[2][3], pb[2][3]; float cycA, cycB;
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
    z.cycA = z.cycB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float bez(const float* p, float c) {
    const float cb = (p[2] * (1.0f - c)) + (p[1] * c), ba = (p[1] * (1.0f - c)) + (p[0] * c);
    return (p[1] + (cb * (1.0f - c)) + (ba * c)) * 0.5f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float treble_x = s->p[P_TREBLE_X]; (void)treble_x;
    const float mid = s->p[P_MID]; (void)mid;
    const float bass_x = s->p[P_BASS_X]; (void)bass_x;
    const float bass = s->p[P_BASS]; (void)bass;
    const float tG = (treble * 2.0f) * (treble * 2.0f), mG = (mid * 2.0f) * (mid * 2.0f), bG = (bass * 2.0f) * (bass * 2.0f);
    float dA = treble_x / overallscale; dA = dA < 0.01f ? 0.01f : (dA > 1.0f ? 1.0f : dA); dA = 1.0f / (float)(int)(1.0f / dA);
    float dB = powf(bass_x, 4.0f) / overallscale; dB = dB < 0.0001f ? 0.0001f : (dB > 1.0f ? 1.0f : dB); dB = 1.0f / (float)(int)(1.0f / dB);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float in[2] = {l, r}; float o[2];
      z.cycA += dA;
      const bool hitA = z.cycA > 1.0f; if (hitA) z.cycA = 0.0f;
      float m[2], t[2];
      for (int c = 0; c < 2; c++) {
        if (hitA) { z.pa[c][2] = z.pa[c][1]; z.pa[c][1] = z.pa[c][0]; z.pa[c][0] = in[c]; }
        m[c] = bez(z.pa[c], z.cycA); t[c] = in[c] - m[c];
      }
      z.cycB += dB;
      const bool hitB = z.cycB > 1.0f; if (hitB) z.cycB = 0.0f;
      for (int c = 0; c < 2; c++) {
        if (hitB) { z.pb[c][2] = z.pb[c][1]; z.pb[c][1] = z.pb[c][0]; z.pb[c][0] = in[c]; }
        const float b = bez(z.pb[c], z.cycB);
        o[c] = (b * bG) + ((m[c] - b) * mG) + (t[c] * tG);
      }
      l = o[0]; r = o[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
