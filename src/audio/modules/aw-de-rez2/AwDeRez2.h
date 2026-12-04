#pragma once
/* DEREZ2 (MESURES §426) — Airwindows' DeRez2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DeRez2: a sample-rate reducer (held samples, interpolated at the new rate and softened) and a bit crusher in the
 * µ-law domain, « Dur » blending a raw quantizer with the µ-law one. The quantizing loop of the original is
 * written in closed form (ceil).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeRez2 {
  enum { P_RATE, P_REZ, P_HARD, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float held[2], last[2], lastOut[2], lastDry[2]; float incA, incB, pos;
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
    const float rate = s->p[P_RATE]; (void)rate;
    const float rez = s->p[P_REZ]; (void)rez;
    const float hard = s->p[P_HARD]; (void)hard;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float targetA = (rate * rate * rate) + 0.0005f; if (targetA > 1.0f) targetA = 1.0f;
    const float soften = (1.0f + targetA) / 2.0f;
    const float targetB = ((1.0f - rez) * (1.0f - rez) * (1.0f - rez)) / 3.0f;
    targetA /= overallscale;
    constexpr float L256 = 5.545177444479562f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.incA = ((z.incA * 999.0f) + targetA) / 1000.0f;
      z.incB = ((z.incB * 999.0f) + targetB) / 1000.0f;
      z.pos += z.incA;
      const bool tick = z.pos > 1.0f;
      if (tick) z.pos -= 1.0f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = z.held[c];
        if (tick) {
          z.held[c] = (z.last[c] * z.pos) + (dry * (1.0f - z.pos));
          v = (v * (1.0f - soften)) + (z.held[c] * soften);
        }
        if (v != z.lastOut[c]) { const float t = v; v = (v * hard) + (z.lastDry[c] * (1.0f - hard)); z.lastOut[c] = t; }
        else z.lastOut[c] = v;
        z.lastDry[c] = dry;
        float t = v;
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        if (v > 0.0f) v = logf(1.0f + (255.0f * v)) / L256;
        else if (v < 0.0f) v = -logf(1.0f + (255.0f * -v)) / L256;
        v = (t * hard) + (v * (1.0f - hard));
        if (z.incB > 0.0005f) {
          if (v > 0.0f) v = z.incB * ceilf(v / z.incB);
          else if (v < 0.0f) v = -z.incB * ceilf(-v / z.incB);
          v *= (1.0f - z.incB);
        }
        t = v;
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        if (v > 0.0f) v = (powf(256.0f, v) - 1.0f) / 255.0f;
        else if (v < 0.0f) v = -(powf(256.0f, -v) - 1.0f) / 255.0f;
        v = (t * hard) + (v * (1.0f - hard));
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
        z.last[c] = dry;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
