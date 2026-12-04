#pragma once
/* PURESTDUALPAN (MESURES §426) — Airwindows' PurestDualPan (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PurestDualPan: a volume and a pan for each side, glided over the block.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestDualPan {
  enum { P_L_VOL, P_L_PAN, P_R_VOL, P_R_PAN, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float gL[2], pL[2], gR[2], pR[2];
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
    z.gL[0] = z.gL[1] = 0.5f; z.gR[0] = z.gR[1] = 0.5f; z.pR[0] = z.pR[1] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float l_vol = s->p[P_L_VOL]; (void)l_vol;
    const float l_pan = s->p[P_L_PAN]; (void)l_pan;
    const float r_vol = s->p[P_R_VOL]; (void)r_vol;
    const float r_pan = s->p[P_R_PAN]; (void)r_pan;
    z.gL[0] = z.gL[1]; z.gL[1] = l_vol; z.pL[0] = z.pL[1]; z.pL[1] = l_pan;
    z.gR[0] = z.gR[1]; z.gR[1] = r_vol; z.pR[0] = z.pR[1]; z.pR[1] = r_pan;
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      float LpR = ((z.pL[0] * t) + (z.pL[1] * (1.0f - t))) * 1.57079633f; float LpL = 1.57079633f - LpR;
      LpR = sinf(LpR); LpL = sinf(LpL);
      float gl = ((z.gL[0] * t) + (z.gL[1] * (1.0f - t))) * 2.0f; gl = powf(gl, gl + 0.618033988749894848f);
      float RpR = ((z.pR[0] * t) + (z.pR[1] * (1.0f - t))) * 1.57079633f; float RpL = 1.57079633f - RpR;
      RpR = sinf(RpR); RpL = sinf(RpL);
      float gr = ((z.gR[0] * t) + (z.gR[1] * (1.0f - t))) * 2.0f; gr = powf(gr, gr + 0.618033988749894848f);
      const float a = l, b = r;
      l = (LpL * gl * a) + (RpL * gr * b);
      r = (LpR * gl * a) + (RpR * gr * b);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
