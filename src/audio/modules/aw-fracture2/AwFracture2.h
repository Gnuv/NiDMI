#pragma once
/* FRACTURE2 (MESURES §425) — Airwindows' Fracture2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a wavefolder: the signal driven, made hotter in up to eight stages, then folded through a
 * sine — past ±π/2 the threshold says how far the fold goes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFracture2 {
  enum { P_DRIVE, P_STAGES, P_THRESH, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dA, dB, tA, tB, oA, oB, wA, wB;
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
    z.dA = z.dB = 1.0f; z.tA = z.tB = 0.5f; z.oA = z.oB = 1.0f; z.wA = z.wB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float stages = s->p[P_STAGES]; (void)stages;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    z.dA = z.dB; z.dB = drive * 10.0f; z.tA = z.tB; z.tB = thresh; z.oA = z.oB; z.oB = output; z.wA = z.wB; z.wB = dry_wet;
    const int nst = (int)stages; int frn = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float ft = (float)frn-- / (float)frames;
      const float density = z.dA * ft + z.dB * (1.0f - ft), threshold = z.tA * ft + z.tB * (1.0f - ft);
      const float outG = z.oA * ft + z.oB * (1.0f - ft), wet = z.wA * ft + z.wB * (1.0f - ft);
      float x[2] = {l * density, r * density}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        for (int k = 0; k < nst && fabsf(x[c]) < 1.0e15f; k++) x[c] *= (fabsf(x[c]) + 1.0f);
        if (x[c] > 1.57079633f) x[c] = sinf(x[c]) * threshold + (1.0f - threshold);
        else if (x[c] < -1.57079633f) x[c] = sinf(x[c]) * threshold - (1.0f - threshold);
        else x[c] = sinf(x[c]);
        x[c] *= outG;
        if (wet != 1.0f) x[c] = x[c] * wet + d[c] * (1.0f - wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
