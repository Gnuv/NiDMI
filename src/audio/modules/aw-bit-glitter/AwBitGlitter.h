#pragma once
/* BITGLITTER (MESURES §424) — Airwindows' BitGlitter (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a sample-rate and bit crusher of two interleaved holds (one at the golden ratio), each
 * quantised away from zero — the glitter of an old sampler.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBitGlitter {
  enum { P_INPUT, P_GLITTER, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ataLast[2], ataHalf[2], last[2], heldA[2], heldB[2], posA[2], posB[2], lastOut[2];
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
  static inline float bgQuant(float x, float rez) {
    if (x > 0.0f) x = -floorf(-x / rez) * rez;        // upward to the next step
    else if (x < 0.0f) x = floorf(x / rez) * rez;
    x *= 1.0f - rez;
    return fabsf(x) < rez ? 0.0f : x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float glitter = s->p[P_GLITTER]; (void)glitter;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float factor = glitter + 1.0f; factor = powf(factor, 7.0f) + 2.0f;
    int divvy = (int)(factor * overallscale); if (divvy < 1) divvy = 1;
    const float rateA = 1.0f / (float)divvy, rezA = 0.0016666666666667f;
    const float rateB = 1.61803398875f / (float)divvy, rezB = 0.0026666666666667f;
    const float ingain = powf(10.0f, input / 14.0f), outgain = powf(10.0f, output / 14.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = x[c] * ingain;
        v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        v *= 1.2533141373155f;
        const float av = fabsf(v);
        v = sinf(v * av) / (av == 0.0f ? 1.0f : av);
        z.ataHalf[c] = (v + z.ataLast[c]) / 2.0f;
        z.ataLast[c] = v;
        z.posA[c] += rateA;
        float o = z.heldA[c];
        if (z.posA[c] > 1.0f) { z.posA[c] -= 1.0f; z.heldA[c] = z.last[c] * z.posA[c] + v * (1.0f - z.posA[c]); o = o * 0.5f + z.heldA[c] * 0.5f; }
        v = bgQuant(o, rezA);
        z.posB[c] += rateB;
        o = z.heldB[c];
        if (z.posB[c] > 1.0f) { z.posB[c] -= 1.0f; z.heldB[c] = z.last[c] * z.posB[c] + z.ataHalf[c] * (1.0f - z.posB[c]); o = o * 0.5f + z.heldB[c] * 0.5f; }
        z.ataHalf[c] = bgQuant(o, rezB);
        v = (v + z.ataHalf[c]) / 2.0f;
        o = v * (1.0f - dry_wet / 2.0f) + z.lastOut[c] * (dry_wet / 2.0f);
        z.lastOut[c] = v;
        o *= outgain;
        if (dry_wet < 1.0f) o = d[c] * (1.0f - dry_wet) + o * dry_wet;
        x[c] = o;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
