#pragma once
/* BUTTERCOMP2 (MESURES §424) — Airwindows' ButterComp2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the « butter » compressor: the positive and negative halves of the wave each squeezed by
 * their own slow gains, two sets interleaved — a soft, even glue.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwButterComp2 {
  enum { P_COMPRESS, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ctl[2][4], tpos[2], tneg[2], lastOut[2]; bool flip;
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
    for (int c = 0; c < 2; c++) { for (int k = 0; k < 4; k++) z.ctl[c][k] = 1.0f; z.tpos[c] = z.tneg[c] = 1.0f; }
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float compress = s->p[P_COMPRESS]; (void)compress;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float inputgain = powf(10.0f, compress * 14.0f / 20.0f);
    const float compfactor = 0.012f * (compress / 135.0f);
    const float outputgain = (inputgain - 1.0f) / 1.5f + 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      const int a = z.flip ? 0 : 1;   // ctl: A pos, B pos, A neg, B neg
      for (int c = 0; c < 2; c++) {
        float v = x[c] * inputgain;
        float divisor = compfactor / (1.0f + fabsf(z.lastOut[c])) / overallscale;
        const float rem = divisor; divisor = 1.0f - divisor;
        float ip = v + 1.0f; if (ip < 0.0f) ip = 0.0f;
        float op = ip / 2.0f; if (op > 1.0f) op = 1.0f;
        ip *= ip; z.tpos[c] = z.tpos[c] * divisor + ip * rem;
        const float cp = 1.0f / (z.tpos[c] * z.tpos[c]);
        float in = -v + 1.0f; if (in < 0.0f) in = 0.0f;
        float on = in / 2.0f; if (on > 1.0f) on = 1.0f;
        in *= in; z.tneg[c] = z.tneg[c] * divisor + in * rem;
        const float cn = 1.0f / (z.tneg[c] * z.tneg[c]);
        if (v > 0.0f) z.ctl[c][a] = z.ctl[c][a] * divisor + cp * rem;
        else z.ctl[c][2 + a] = z.ctl[c][2 + a] * divisor + cn * rem;
        v *= z.ctl[c][a] * op + z.ctl[c][2 + a] * on;
        v /= outputgain;
        v *= output;
        if (dry_wet < 1.0f) v = v * dry_wet + d[c] * (1.0f - dry_wet);
        z.lastOut[c] = v; x[c] = v;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
