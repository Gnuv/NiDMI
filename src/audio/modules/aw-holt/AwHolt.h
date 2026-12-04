#pragma once
/* HOLT (MESURES §426) — Airwindows' Holt (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Holt: a lowpass made of Holt's double exponential smoothing (level and trend, the forecasting method), up to
 * four poles in series (« Pôles », continuous), a sine soft clip after.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHolt {
  enum { P_FREQ, P_RESO, P_POLES, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ps[4][2], pt[4][2];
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
    const float freq = s->p[P_FREQ]; (void)freq;
    const float reso = s->p[P_RESO]; (void)reso;
    const float poles = s->p[P_POLES]; (void)poles;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float alpha = powf(freq, 4.0f) + 0.00001f; if (alpha > 1.0f) alpha = 1.0f;
    const float beta = (alpha * reso * reso) + 0.00001f;
    alpha += ((1.0f - beta) * powf(freq, 3.0f)); if (alpha > 1.0f) alpha = 1.0f;
    float w[4] = {1.0f, 1.0f, 1.0f, poles * 4.0f};
    if (w[3] < 1.0f) { w[0] = w[3]; w[1] = 0.0f; w[2] = 0.0f; w[3] = 0.0f; }
    else if (w[3] < 2.0f) { w[1] = w[3] - 1.0f; w[2] = 0.0f; w[3] = 0.0f; }
    else if (w[3] < 3.0f) { w[2] = w[3] - 2.0f; w[3] = 0.0f; }
    else w[3] -= 3.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float v = d;
        for (int st = 0; st < 4; st++) {
          if (w[st] <= 0.0f) continue;
          const float trend = (beta * (v - z.ps[st][c])) + ((0.999f - beta) * z.pt[st][c]);
          const float fc = z.ps[st][c] + z.pt[st][c];
          v = (alpha * v) + ((0.999f - alpha) * fc);
          z.ps[st][c] = v; z.pt[st][c] = trend;
          v = (v * w[st]) + ((st == 0 ? d : z.ps[st - 1][c]) * (1.0f - w[st]));
        }
        if (output < 1.0f) v *= output;
        if (v > 1.2533141373f) v = 1.2533141373f; if (v < -1.2533141373f) v = -1.2533141373f;
        const float a = fabsf(v);
        v = a == 0.0f ? 0.0f : sinf(v * a) / a;
        io[c] = dry_wet < 1.0f ? (v * dry_wet) + (d * (1.0f - dry_wet)) : v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
