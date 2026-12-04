#pragma once
/* ANGLEEQ (MESURES §426) — Airwindows' AngleEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a three-band EQ of "angle" filters: chains of up to 35 one-pole stages tracking position and angle,
 * the treble, the mids and the lows split by them and set apart, with Inv/Wet.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwAngleEQ {
  enum { P_HIGH, P_MID, P_LOW, P_HI_FREQ, P_MHI_FREQ, P_MLO_FREQ, P_LO_FREQ, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hp[2][37], ha[2][37], mhp[2][37], mha[2][37], mlp[2][37], mla[2][37], lp[2][37], la[2][37];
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
  static inline float angle(float x, float f, float* pos, float* ang, int n, float* sub) {
    for (int c = 0; c < n; c++) {
      ang[c] = (ang[c] * (1.0f - f)) + ((x - pos[c]) * f);
      x = ((pos[c] + (ang[c] * f)) * (1.0f - f)) + (x * f);
      pos[c] = ((pos[c] + (ang[c] * f)) * (1.0f - f)) + (x * f);
      if (sub) *sub -= x * (1.0f / n);
    }
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high = s->p[P_HIGH]; (void)high;
    const float mid = s->p[P_MID]; (void)mid;
    const float low = s->p[P_LOW]; (void)low;
    const float hi_freq = s->p[P_HI_FREQ]; (void)hi_freq;
    const float mhi_freq = s->p[P_MHI_FREQ]; (void)mhi_freq;
    const float mlo_freq = s->p[P_MLO_FREQ]; (void)mlo_freq;
    const float lo_freq = s->p[P_LO_FREQ]; (void)lo_freq;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    const float highVol = powf(high * 2.0f, 2.0f), midVol = powf(mid * 2.0f, 2.0f), lowVol = powf(low * 2.0f, 2.0f);
    const float hF = powf(hi_freq, overallscale), mhF = powf(mhi_freq, overallscale);
    const float mlF = powf(mlo_freq, overallscale + 3.0f), lF = powf(lo_freq, overallscale + 3.0f);
    float dry = 2.0f - (inv_wet * 2.0f); if (dry > 1.0f) dry = 1.0f;
    const float wet = (inv_wet * 2.0f) - 1.0f;
    const int nH = (int)ceilf(3.0f + hF * 32.0f), nMH = (int)ceilf(3.0f + mhF * 32.0f);
    const int nML = (int)ceilf(3.0f + mlF * 32.0f), nL = (int)ceilf(3.0f + lF * 32.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        float hs = d, ms = d;
        angle(d, hF, z.hp[c], z.ha[c], nH, &hs);
        const float lo = angle(d, mlF, z.mhp[c], z.mha[c], nML, &ms);
        ms = angle(ms, mhF, z.mlp[c], z.mla[c], nMH, nullptr);
        const float ls = angle(lo, lF, z.lp[c], z.la[c], nL, nullptr);
        io[c] = (d * dry) + (((hs * highVol) + (ms * midVol) + (ls * lowVol)) * wet);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
