#pragma once
/* FATHOMFIVE (MESURES §425) — Airwindows' FathomFive (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a bass synthesizer: a sub-octave from the zero crossings, the root and the sub through a
 * cubic saturation of the lows and two lowpasses.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFathomFive {
  enum { P_ROOT, P_SUB, P_FREQ, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA[2], iB[2], iC[2], iD[2]; bool neg[2], subOct[2];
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
    const float root = s->p[P_ROOT]; (void)root;
    const float sub = s->p[P_SUB]; (void)sub;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float EQ = 0.01f + ((powf(freq, 4.0f) / s->rate) * 32000.0f);
    const float dcblock = EQ / 320.0f, basstrim = (0.01f / EQ) + 1.0f;
    float wet = dry_wet * 2.0f, dry = 2.0f - wet; if (wet > 1.0f) wet = 1.0f; if (dry > 1.0f) dry = 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        if (x[c] > 0.0f) { if (z.neg[c]) z.subOct[c] = !z.subOct[c]; z.neg[c] = false; } else z.neg[c] = true;
        z.iD[c] = (z.iD[c] * (1.0f - EQ)) + (x[c] * EQ);
        const float b = fabsf(z.iD[c]);
        float t = z.subOct[c] ? b * sub : -b * sub;
        t += x[c] * root;
        z.iA[c] += t * EQ;
        z.iA[c] -= z.iA[c] * z.iA[c] * z.iA[c] * EQ;
        if (z.iA[c] > dcblock) z.iA[c] -= dcblock; else if (z.iA[c] < -dcblock) z.iA[c] += dcblock; else z.iA[c] = 0.0f;
        t = z.iA[c] * basstrim;
        z.iB[c] = (z.iB[c] * (1.0f - EQ)) + (t * EQ);
        z.iC[c] = (z.iC[c] * (1.0f - EQ)) + (z.iB[c] * EQ);
        x[c] = x[c] * dry + z.iC[c] * wet;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
