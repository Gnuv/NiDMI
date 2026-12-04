#pragma once
/* BITDUALPAN (MESURES §423) — Airwindows' BitDualPan (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a volume and a pan for each input channel, in whole bit shifts (6 dB steps): clean,
 * exact, and coarse on purpose.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBitDualPan {
  enum { P_L_VOL, P_L_PAN, P_R_VOL, P_R_PAN, P_COUNT };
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
  static inline void bitPan(float vol, float pan, float& gl, float& gr) {   // gains by whole bit shifts, as upstream
    const float g = vol * 0.5f + 0.05f;
    const int bits = (int)floorf(1.0f / g);
    int sl = bits - 3, sr = bits - 3;
    const float pc = pan * 2.0f - 1.0f;
    const float att = 1.0f - fabsf(pc);
    int panBits = 20; if (att > 0.0f) panBits = (int)floorf(1.0f / att);
    if (pc > 0.25f) sl += panBits;
    if (pc < -0.25f) sr += panBits;
    sl = sl < -2 ? -2 : (sl > 17 ? 17 : sl); sr = sr < -2 ? -2 : (sr > 17 ? 17 : sr);
    gl = sl == 17 ? 0.0f : exp2f((float)-sl);
    gr = sr == 17 ? 0.0f : exp2f((float)-sr);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float l_vol = s->p[P_L_VOL]; (void)l_vol;
    const float l_pan = s->p[P_L_PAN]; (void)l_pan;
    const float r_vol = s->p[P_R_VOL]; (void)r_vol;
    const float r_pan = s->p[P_R_PAN]; (void)r_pan;
    float LgL, LgR, RgL, RgR;
    bitPan(l_vol, l_pan, LgL, LgR);
    bitPan(r_vol, r_pan, RgL, RgR);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float ml = l, mr = r;
      l = ml * LgL + mr * RgL;
      r = ml * LgR + mr * RgR;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
