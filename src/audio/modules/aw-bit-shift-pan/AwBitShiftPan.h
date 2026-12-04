#pragma once
/* BITSHIFTPAN (MESURES §419) — Airwindows' BitShiftPan (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: volume and pan by bit shifts only — every gain an exact power of two, the pan a shift of
 * the far side past a quarter of the way.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBitShiftPan {
  enum { P_VOL, P_PAN, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
  static inline float pow2neg(int bits) {   // 2^-bits, bits -2..17 (17: silence)
    if (bits >= 17) return 0.0f;
    float g = 1.0f;
    for (int b = 0; b < bits; b++) g *= 0.5f;
    for (int b = 0; b > bits; b--) g *= 2.0f;
    return g;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float vol = s->p[P_VOL]; (void)vol;
    const float pan = s->p[P_PAN]; (void)pan;
    const float gainControl = vol * 0.5f + 0.05f;
    const int gainBits = (int)floorf(1.0f / gainControl);
    int shL = gainBits - 3, shR = gainBits - 3;
    const float att = 1.0f - fabsf(pan);
    const int panBits = att > 0.0f ? (int)floorf(1.0f / att) : 20;
    if (pan > 0.25f) shL += panBits;
    if (pan < -0.25f) shR += panBits;
    if (shL < -2) shL = -2; if (shL > 17) shL = 17;
    if (shR < -2) shR = -2; if (shR > 17) shR = 17;
    const float gL = pow2neg(shL), gR = pow2neg(shR);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l *= gL; r *= gR;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
