#pragma once
/* CONSOLELABUSS (MESURES §426) — Airwindows' ConsoleLABuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the bus of ConsoleLA: a sub-bass trim, a soft clip, a slew clamp, its master fader glided and set
 * three times along the way.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsoleLABuss {
  enum { P_MASTER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastS[2], sA[2], sB[2], sC[2]; float gA, gB;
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
    const float thresh = 0.718f / overallscale, subTrim = 0.0011f / overallscale;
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
        float sub = x * subTrim;
        float sc = 0.5f + fabsf(sub * 0.5f);
        sub = (z.sA[c] + (sinf(z.sA[c] - sub) * sc)); z.sA[c] = sub * sc;
        sc = 0.5f + fabsf(sub * 0.5f);
        sub = (z.sB[c] + (sinf(z.sB[c] - sub) * sc)); z.sB[c] = sub * sc;
        sc = 0.5f + fabsf(sub * 0.5f);
        sub = (z.sC[c] + (sinf(z.sC[c] - sub) * sc)); z.sC[c] = sub * sc;
        sub = sub > 0.25f ? 0.25f : (sub < -0.25f ? -0.25f : sub);
        x -= sub * 16.0f;
        if (gain < 1.0f) x *= gain;
        x = x > 2.8f ? 2.8f : (x < -2.8f ? -2.8f : x);
        x = x > 0.0f ? (x * 2.0f) / (3.0f - x) : -(x * -2.0f) / (3.0f + x);
        if (gain < 1.0f) x *= gain;
        float tmp = x; float& ls = z.lastS[c];
        const float clamp = x - ls, sinew = thresh * cosf(ls);
        if (clamp > sinew) tmp = ls + sinew;
        if (-clamp > sinew) tmp = ls - sinew;
        x = ls = tmp;
        if (ls > 1.0f) ls = 1.0f; if (ls < -1.0f) ls = -1.0f;
        if (gain < 1.0f) x *= gain;
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
