#pragma once
/* POWERSAG2 (MESURES §425) — Airwindows' PowerSag2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the sag of a power supply: a long running sum of the level pulls the gain down after loud
 * passages — inverted, only what it took away.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPowerSag2 {
  enum { P_RANGE, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dL[16386], dR[16386], ctl[2]; int gc;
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
    const float range = s->p[P_RANGE]; (void)range;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    const float depth = range * range * range * range;
    const int offset = (int)(depth * 16383.0f) + 1;
    const float sq = sqrtf((float)offset);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gc < 0 || z.gc > 16384) z.gc = 16384;
      float x[2] = {l, r}; float d[2] = {l, r};
      float* buf[2] = {z.dL, z.dR};
      int at = z.gc + offset; if (at > 16384) at -= 16384;
      for (int c = 0; c < 2; c++) {
        buf[c][z.gc] = fabsf(x[c]);
        z.ctl[c] += buf[c][z.gc];
        z.ctl[c] -= buf[c][at];
        if (z.ctl[c] > offset) z.ctl[c] = (float)offset; if (z.ctl[c] < 0.0f) z.ctl[c] = 0.0f;
        const float burst = x[c] * (z.ctl[c] / sq);
        float clamp = x[c] / (burst == 0.0f ? 1.0f : burst);
        if (clamp > 1.0f) clamp = 1.0f; if (clamp < 0.0f) clamp = 0.0f;
        x[c] *= clamp;
        const float diff = d[c] - x[c];
        if (inv_wet < 0.0f) d[c] *= (inv_wet + 1.0f);
        x[c] = d[c] - (diff * inv_wet);
      }
      z.gc--;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
