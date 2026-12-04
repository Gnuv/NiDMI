#pragma once
/* RINGMODULATOR (MESURES §426) — Airwindows' RingModulator (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: RingModulator: each side shaped by its own sine, the way LRConvolve2 shapes one side by the other —
 * two frequencies, a « Soar » that lifts the quiet, a mix.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwRingModulator {
  enum { P_FREQ_L, P_FREQ_R, P_SOAR, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pos[2], incA[2], incB[2];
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
  static inline float ringOne(float x, float sn, float soar) {
    float snM = fabsf(sn) + (soar * soar), inM = fabsf(x);
    if (inM < snM) { inM = fabsf(sn); snM = fabsf(x) + (soar * soar); }
    const float v = sqrtf(inM / snM) * snM;
    float o = 0.0f;
    if ((x > 0.0f && sn > 0.0f) || (x < 0.0f && sn < 0.0f)) { o = v - soar; if (o < 0.0f) o = 0.0f; }
    if ((x < 0.0f && sn > 0.0f) || (x > 0.0f && sn < 0.0f)) { o = -v + soar; if (o > 0.0f) o = 0.0f; }
    return o;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq_l = s->p[P_FREQ_L]; (void)freq_l;
    const float freq_r = s->p[P_FREQ_R]; (void)freq_r;
    const float soar = s->p[P_SOAR]; (void)soar;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    z.incA[0] = z.incB[0]; z.incB[0] = powf(freq_l, 5.0f) / overallscale;
    z.incA[1] = z.incB[1]; z.incB[1] = powf(freq_r, 5.0f) / overallscale;
    const float sr = 0.3f - (soar * 0.3f), wet = dry_wet * dry_wet;
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        z.pos[c] += (z.incA[c] * t) + (z.incB[c] * (1.0f - t));
        if (z.pos[c] > 6.283185307f) z.pos[c] -= 6.283185307f;
        const float o = ringOne(io[c], sinf(z.pos[c]), sr);
        io[c] = wet != 1.0f ? (o * wet) + (io[c] * (1.0f - wet)) : o;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
