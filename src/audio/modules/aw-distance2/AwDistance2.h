#pragma once
/* DISTANCE2 (MESURES §426) — Airwindows' Distance2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Distance2: Atmosphere's cascade of thirteen slew clamps (a golden-ratio ladder of thresholds) as air absorption,
 * an offset like Loud's, then two averaging lowpasses — a sound moved further away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDistance2 {
  enum { P_DISTANCE, P_DARK, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2][13]; float third[2], lastS[2];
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
    const float distance = s->p[P_DISTANCE]; (void)distance;
    const float dark = s->p[P_DARK]; (void)dark;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static constexpr float TH[13] = {0.618033988749894f, 0.679837387624884f, 0.747821126387373f, 0.82260323902611f,
      0.904863562928721f, 0.995349919221593f, 1.094884911143752f, 1.204373402258128f, 1.32481074248394f,
      1.457291816732335f, 1.603020998405568f, 1.763323098246125f, 1.939655408070737f};
    const float itos = 1.0f / overallscale;
    float softslew = (distance * distance * distance * 24.0f) + 0.6f;
    softslew *= overallscale;
    const float filt = softslew * dark, second = filt / 3.0f, thirdf = filt / 5.0f;
    const float offsetScale = distance * 0.1618f;
    const float levelcorrect = 1.0f + ((filt / 12.0f) * distance);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = io[c];
        const float off = -(z.lastS[c] - v);
        v += off * offsetScale;
        v *= dry_wet;
        v *= softslew;
        float* ls = z.last[c];
        for (int i = 0; i < 13; i++) {
          const float th = TH[i] * itos, cl = v - ls[i];
          if (cl > th) v = ls[i] + th;
          if (-cl > th) v = ls[i] - th;
        }
        for (int i = 12; i > 0; i--) ls[i] = ls[i - 1];
        ls[0] = dry;
        v *= levelcorrect;
        v /= softslew;
        v -= off * offsetScale;
        v += z.third[c] * thirdf; v /= (thirdf + 1.0f);
        v += z.lastS[c] * second; v /= (second + 1.0f);
        z.third[c] = z.lastS[c];
        z.lastS[c] = v;
        v *= levelcorrect;
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
