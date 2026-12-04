#pragma once
/* DEBEZ (MESURES §420) — Airwindows' DeBez (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a sample-rate and bit-depth reducer rebuilt by Bézier curves — « DeBez » left of centre steps
 * to exact divisions, right of it glides; « DeRez » below the middle rounds (a gate on quiet sounds); the
 * last knob goes from inverted to wet.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeBez {
  enum { P_DEBEZ, P_DEREZ, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float A[2], B[2], C[2], samp[2], avgIn[2], avgOut[2]; float cycle; float rezA, rezB, bitA, bitB, wetA, wetB;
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
    z.cycle = 1.0f; z.rezA = z.rezB = 0.5f; z.bitA = z.bitB = 0.5f; z.wetA = z.wetB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float debez = s->p[P_DEBEZ]; (void)debez;
    const float derez = s->p[P_DEREZ]; (void)derez;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    z.rezA = z.rezB; z.rezB = debez * 2.0f;
    z.bitA = z.bitB; z.bitB = derez * 2.0f;
    z.wetA = z.wetB; z.wetB = inv_wet + 1.0f;      // upstream: C·2, its knob 0..1
    bool stepped = true;
    if (z.rezB > 1.0f) { stepped = false; z.rezB = 1.0f - (z.rezB - 1.0f); }
    float rb = z.rezB * z.rezB * z.rezB; rb = rb < 0.0005f ? 0.0005f : (rb > 1.0f ? 1.0f : rb);
    z.rezB = rb;
    const int frac = (int)(1.0f / z.rezB);
    float trim = (float)frac / (frac + 1.0f);
    if (stepped) { z.rezB = 1.0f / frac; trim = 1.0f - z.rezB * trim; }
    else trim = 1.0f - powf(z.rezB * 0.5f, 1.0f / (z.rezB * 0.5f));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      const float t = (float)(frames - 1 - i) / (float)frames;
      const float rez = z.rezA * t + z.rezB * (1.0f - t);
      float bit = z.bitA * t + z.bitB * (1.0f - t) - 1.0f;
      float wet = z.wetA * t + z.wetB * (1.0f - t) - 1.0f;
      float dry = 1.0f - wet;
      if (wet > 1.0f) wet = 1.0f; if (wet < -1.0f) wet = -1.0f;
      if (dry > 1.0f) dry = 1.0f; if (dry < 0.0f) dry = 0.0f;
      z.cycle += rez;
      z.samp[0] += l * rez; z.samp[1] += r * rez;
      if (z.cycle > 1.0f) {
        if (stepped) z.cycle = 0.0f; else z.cycle -= 1.0f;
        const bool crushGate = bit < 0.0f;
        bit = 1.0f - fabsf(bit);
        bit = bit * 16.0f; bit = bit < 0.5f ? 0.5f : (bit > 16.0f ? 16.0f : bit);
        const float bitFactor = exp2f(bit);
        for (int k = 0; k < 2; k++) {
          float v = (z.samp[k] + z.avgIn[k]) * 0.5f;
          z.avgIn[k] = z.samp[k];
          v = floorf(v * bitFactor + (crushGate ? 0.5f / bitFactor : 0.0f)) / bitFactor;
          z.C[k] = z.B[k]; z.B[k] = z.A[k]; z.A[k] = v; z.samp[k] = 0.0f;
        }
      }
      const float X = z.cycle * trim;
      float o[2];
      for (int k = 0; k < 2; k++) {
        const float CB = z.C[k] * (1.0f - X) + z.B[k] * X;
        const float BA = z.B[k] * (1.0f - X) + z.A[k] * X;
        const float CBA = (z.B[k] + CB * (1.0f - X) + BA * X) * 0.125f;
        o[k] = CBA + z.avgOut[k]; z.avgOut[k] = CBA;
      }
      l = wet * o[0] + dry * dryL;
      r = wet * o[1] + dry * dryR;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
