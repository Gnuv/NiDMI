#pragma once
/* BUTTERCOMP (MESURES §426) — Airwindows' ButterComp (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ButterComp: a bipolar, interleaved soft compressor — the positive and negative halves each with their own slow gain,
 * following how far the signal swings from each rail; « Compression » the input gain (up to 14 dB) and the speed.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwButterComp {
  enum { P_COMPRESS, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float cAp[2], cAn[2], tp[2], tn[2]; bool init;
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
    const float compress = s->p[P_COMPRESS]; (void)compress;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float ing = powf(10.0f, (compress * 14.0f) / 20.0f);
    const float outg = ((ing - 1.0f) / 1.5f) + 1.0f;
    const float rem = (0.012f * (compress / 135.0f)) / overallscale, div = 1.0f - rem;
    if (!z.init) { for (int c = 0; c < 2; c++) { z.cAp[c] = z.cAn[c] = z.tp[c] = z.tn[c] = 1.0f; } z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float v = d * ing;
        float ip = v + 1.0f, op = ip / 2.0f; if (op > 1.0f) op = 1.0f;
        ip *= ip; z.tp[c] = (z.tp[c] * div) + (ip * rem);
        const float cp = 1.0f / (z.tp[c] * z.tp[c]);
        float in_ = -v + 1.0f, on = in_ / 2.0f; if (on > 1.0f) on = 1.0f;
        in_ *= in_; z.tn[c] = (z.tn[c] * div) + (in_ * rem);
        const float cn = 1.0f / (z.tn[c] * z.tn[c]);
        if (v > 0.0f) z.cAp[c] = (z.cAp[c] * div) + (cp * rem);
        else z.cAn[c] = (z.cAn[c] * div) + (cn * rem);
        v *= (z.cAp[c] * op) + (z.cAn[c] * on);
        v /= outg;
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
