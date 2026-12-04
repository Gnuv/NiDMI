#pragma once
/* SUZAN (MESURES §425) — Airwindows' Suzan (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: three state-variable lowpasses in series that feed each other’s bandpass through sines — a
 * resonant filter with a voice of its own.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSuzan {
  enum { P_FREQ, P_RESO, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lo[2][3], bd[2][3], fA, fB, rA, rB, oA, oB;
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
    z.fA = z.fB = 0.5f; z.rA = z.rB = 0.5f; z.oA = z.oB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float reso = s->p[P_RESO]; (void)reso;
    const float output = s->p[P_OUTPUT]; (void)output;
    z.fA = z.fB; z.rA = z.rB; z.oA = z.oB;
    z.fB = powf(freq, overallscale + 1.0f) * 1.22f;
    z.rB = (1.0f - reso) * (1.0f - reso); if (z.rB < 0.001f) z.rB = 0.001f;
    z.oB = output / sqrtf(z.rB);
    int szn = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float st = (float)szn-- / (float)frames;
      const float f = z.fA * st + z.fB * (1.0f - st), q = z.rA * st + z.rB * (1.0f - st), o = z.oA * st + z.oB * (1.0f - st);
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* lo = z.lo[c]; float* bd = z.bd[c];
        lo[0] += f * bd[0]; bd[0] += f * ((q * x[c]) - lo[0] - (q * bd[0]));
        x[c] = lo[0] - sinf(bd[2] * 0.5f);
        lo[1] += f * bd[1]; bd[1] += f * ((q * x[c]) - lo[1] - (q * bd[1]));
        x[c] = lo[1] - sinf(bd[0] * 0.5f);
        lo[2] += f * bd[1]; bd[2] += f * ((q * x[c]) - lo[2] - (q * bd[2]));
        x[c] = (lo[2] + sinf(bd[1])) * o;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
