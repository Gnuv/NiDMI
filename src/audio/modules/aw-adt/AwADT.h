#pragma once
/* ADT (MESURES §426) — Airwindows' ADT (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ADT: artificial double tracking — two taps (up to 4 790 samples each, the fourth power of the control),
 * their delays easing toward the setting, each with its level, possibly inverted; a sine soft clip before, its
 * arcsine after, « Marge » the headroom around them.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwADT {
  enum { P_HEADROOM, P_A_DELAY, P_A_LEVEL, P_B_DELAY, P_B_LEVEL, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pl[2][9602]; int gc; float oA, oB; bool init;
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
    const float headroom = s->p[P_HEADROOM]; (void)headroom;
    const float a_delay = s->p[P_A_DELAY]; (void)a_delay;
    const float a_level = s->p[P_A_LEVEL]; (void)a_level;
    const float b_delay = s->p[P_B_DELAY]; (void)b_delay;
    const float b_level = s->p[P_B_LEVEL]; (void)b_level;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float gain = headroom * 0.636f;
    const float tgA = powf(a_delay, 4.0f) * 4790.0f, tgB = powf(b_delay, 4.0f) * 4790.0f;
    const float inA = a_level * 0.5f, inB = b_level * 0.5f;
    if (!z.init) { z.oA = tgA; z.oB = tgB; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (fabsf(z.oA - tgA) > 1000.0f) z.oA = tgA;
      z.oA = ((z.oA * 999.0f) + tgA) / 1000.0f;
      const float fA = z.oA - floorf(z.oA), mA = 1.0f - fA;
      if (fabsf(z.oB - tgB) > 1000.0f) z.oB = tgB;
      z.oB = ((z.oB * 999.0f) + tgB) / 1000.0f;
      const float fB = z.oB - floorf(z.oB), mB = 1.0f - fB;
      if (z.gc < 1 || z.gc > 4800) z.gc = 4800;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        if (gain > 0.0f) v /= gain;
        if (v > 1.2533141373f) v = 1.2533141373f; if (v < -1.2533141373f) v = -1.2533141373f;
        const float a = fabsf(v); v = a == 0.0f ? 0.0f : sinf(v * a) / a;
        float* p = z.pl[c];
        p[z.gc + 4800] = p[z.gc] = v;
        float total = 0.0f;
        if (inA != 0.0f) {
          const int k = z.gc + (int)floorf(z.oA);
          float tp = (p[k] * mA) + p[k + 1] + (p[k + 2] * fA);
          tp -= (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
          total += tp * inA;
        }
        if (inB != 0.0f) {
          const int k = z.gc + (int)floorf(z.oB);
          float tp = (p[k] * mB) + p[k + 1] + (p[k + 2] * fB);
          tp -= (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
          total += tp * inB;
        }
        v += total;
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        v = asinf(v) * gain;
        if (output < 1.0f) v *= output;
        io[c] = v;
      }
      z.gc--;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
