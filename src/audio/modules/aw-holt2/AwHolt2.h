#pragma once
/* HOLT2 (MESURES §426) — Airwindows' Holt2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Holt2: a resonant lowpass made of Holt’s double exponential smoothing (level and trend, forecast one sample
 * ahead), cascaded up to eight times — Poles fades the stages in one after another.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwHolt2 {
  enum { P_FREQ, P_RESO, P_POLES, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ps[2][8], pt[2][8];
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
    float alpha = (freq * freq * freq * freq) + 0.00001f;
    if (alpha > 1.0f) alpha = 1.0f;
    const float rc = (reso * 0.15f) + 0.12f;
    const float beta = alpha * rc * rc;
    alpha += (1.0f - beta) * freq * freq * freq;
    if (alpha > 1.0f) alpha = 1.0f;
    float w[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    const float hw = poles * 8.0f;
    int full = (int)hw; if (full > 7) full = 7;
    for (int i = 0; i < full; i++) w[i] = 1.0f;
    w[full] = hw - (float)full;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = dry;
        for (int i = 0; i < 8; i++) {
          if (w[i] <= 0.0f) continue;
          const float trend = (beta * (v - z.ps[c][i])) + ((0.999f - beta) * z.pt[c][i]);
          const float forecast = z.ps[c][i] + z.pt[c][i];
          v = (alpha * v) + ((0.999f - alpha) * forecast);
          z.ps[c][i] = v; z.pt[c][i] = trend;
          v = (v * w[i]) + ((i == 0 ? dry : z.ps[c][i - 1]) * (1.0f - w[i]));
        }
        if (output < 1.0f) v *= output;
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
