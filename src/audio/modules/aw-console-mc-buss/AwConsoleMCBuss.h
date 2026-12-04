#pragma once
/* CONSOLEMCBUSS (MESURES §426) — Airwindows' ConsoleMCBuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the bus of ConsoleMC: a sub-bass trim, a blend of two arcsines, a slew clamp, its master fader glided
 * and set three times along the way.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsoleMCBuss {
  enum { P_MASTER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastS[2], sub[2][4]; float gA, gB;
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
    z.gA = z.gB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float master = s->p[P_MASTER]; (void)master;
    z.gA = z.gB; z.gB = sqrtf(master);
    const float thresh = 0.5171104f / overallscale, subTrim = 0.001f / overallscale;
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      const float gain = (z.gA * t) + (z.gB * (1.0f - t));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c];
        float sb = x * subTrim;
        for (int k = 0; k < 4; k++) {
          const float sc = 0.5f + fabsf(sb * 0.5f);
          sb = z.sub[c][k] + (sinf(z.sub[c][k] - sb) * sc); z.sub[c][k] = sb * sc;
        }
        sb = sb > 0.25f ? 0.25f : (sb < -0.25f ? -0.25f : sb);
        x -= sb * 16.0f;
        if (gain < 1.0f) x *= gain;
        x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
        x = ((asinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x))) * 0.618033988749894848f) + (asinf(x) * 0.381966011250105f);
        if (gain < 1.0f) x *= gain;
        float& ls = z.lastS[c];
        float tmp = x; const float clamp = x - ls;
        if (ls > 1.0f) ls = 1.0f; if (ls < -1.0f) ls = -1.0f;
        const float sinew = thresh * cosf(ls);
        if (clamp > sinew) tmp = ls + sinew;
        if (-clamp > sinew) tmp = ls - sinew;
        x = ls = tmp;
        if (gain < 1.0f) x *= gain;
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
