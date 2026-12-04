#pragma once
/* DEESS (MESURES §426) — Airwindows' DeEss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DeEss: a de-esser that hears sibilance as the second difference of the signal — the faster the change of slope, the
 * more it splits the highs off (a level-dependent one-pole, « Fréquence ») and turns them down, by up to « Max DS »;
 * two interleaved paths, as the original. Its tiny noise source (a denormal guard) is left out.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeEss {
  enum { P_INTENSITY, P_MAX_DS, P_FREQ, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float s1[2], s2[2], s3[2]; float iA[2], iB[2], rA[2], rB[2]; bool flip, init;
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

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float intensity = s->p[P_INTENSITY]; (void)intensity;
    const float max_ds = s->p[P_MAX_DS]; (void)max_ds;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float inten = powf(intensity, 5.0f) * (8192.0f / overallscale);
    const float maxd = 1.0f / powf(10.0f, max_ds / 20.0f);
    const float iirAmt = (freq * freq) / overallscale;
    if (!z.init) { for (int c = 0; c < 2; c++) z.rA[c] = z.rB[c] = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        z.s3[c] = z.s2[c]; z.s2[c] = z.s1[c]; z.s1[c] = v;
        const float m1 = (z.s1[c] - z.s2[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
        const float m2 = (z.s2[c] - z.s3[c]) * ((z.s1[c] - z.s2[c]) / 1.3f);
        float sense = fabsf((m1 - m2) * ((m1 - m2) / 1.3f));
        const float atk = 7.0f + (sense * 1024.0f);
        sense = 1.0f + (inten * inten * sense);
        if (sense > inten) sense = inten;
        const float rec = 1.0f + (0.01f / (sense > 1.0e-9f ? sense : 1.0e-9f));
        const float off = 1.0f - fabsf(v);
        float& iir = z.flip ? z.iA[c] : z.iB[c];
        float& ratio = z.flip ? z.rA[c] : z.rB[c];
        iir = (iir * (1.0f - (off * iirAmt))) + (v * (off * iirAmt));
        if (ratio < sense) ratio = ((ratio * atk) + sense) / (atk + 1.0f);
        else ratio = 1.0f + ((ratio - 1.0f) / rec);
        if (ratio > maxd) ratio = maxd;
        io[c] = iir + ((v - iir) / ratio);
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
