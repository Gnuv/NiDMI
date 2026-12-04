#pragma once
/* UNBOX (MESURES §424) — Airwindows' UnBox (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: takes the « box » out of a saturated sound: the saturation is computed on averaged highs, and
 * only its low-mid difference is put back — the warmth without the fizz.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwUnBox {
  enum { P_INPUT, P_UNBOX, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float a[2][5], b[2][5], c[2][10], iirA[2], iirB[2];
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
  static inline void tapWeights(float* f, int n, float gain, float div) {
    for (int k = 0; k < n; k++) { if (gain > 1.0f) { f[k] = 1.0f; gain -= 1.0f; } else { f[k] = gain; gain = 0.0f; } }
    if (div < 1.0f) div = 1.0f;
    for (int k = 0; k < n; k++) f[k] /= div;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float unbox = s->p[P_UNBOX]; (void)unbox;
    const float output = s->p[P_OUTPUT]; (void)output;
    float ub = unbox + 1.0f; ub *= ub;
    const float iirAmount = ub * 0.00052f / overallscale;
    float e[5], f[10];
    tapWeights(e, 5, ub, ub);
    tapWeights(f, 10, ub * 2.0f, ub * 2.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        float v = x[ch] * input;
        const float dry = v;
        float* qa = z.a[ch];
        for (int k = 4; k > 0; k--) qa[k] = qa[k - 1];
        qa[0] = v; v = 0.0f; for (int k = 0; k < 5; k++) v += qa[k] * e[k];
        float* qb = z.b[ch];
        for (int k = 4; k > 0; k--) qb[k] = qb[k - 1];
        qb[0] = v; v = 0.0f; for (int k = 0; k < 5; k++) v += qb[k] * e[k];
        v *= ub;
        v = v > 1.2533141373155f ? 1.2533141373155f : (v < -1.2533141373155f ? -1.2533141373155f : v);
        const float av = fabsf(v);
        v = sinf(v * av) / (av == 0.0f ? 1.0f : av);
        v /= ub;
        float acc = dry - v;
        float* qc = z.c[ch];
        for (int k = 9; k > 0; k--) qc[k] = qc[k - 1];
        qc[0] = acc; acc = 0.0f; for (int k = 0; k < 10; k++) acc += qc[k] * f[k];
        z.iirA[ch] = z.iirA[ch] * (1.0f - iirAmount) + acc * iirAmount; acc -= z.iirA[ch];
        z.iirB[ch] = z.iirB[ch] * (1.0f - iirAmount) + acc * iirAmount; acc -= z.iirB[ch];
        x[ch] = (dry - acc) * output;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
