#pragma once
/* ADCLIP8 (MESURES §426) — Airwindows' ADClip8 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ADClip8: a loudness clipper of up to six stages, each softening the samples around an over (one
 * 44.1 kHz sample of latency each), with its listening modes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwADClip8 {
  enum { P_BOOST, P_CEILING, P_MODE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2][8], inter[2][17][8]; bool wp[2][8], wn[2][8];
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
    const float boost = s->p[P_BOOST]; (void)boost;
    const float ceiling = s->p[P_CEILING]; (void)ceiling;
    const float mode = s->p[P_MODE]; (void)mode;
    int sp = (int)floorf(overallscale); if (sp < 1) sp = 1; if (sp > 16) sp = 16;
    float gain = powf(10.0f, (boost * 18.0f) / 20.0f);
    const float ceil = (1.0f + (ceiling * 0.23594733f)) * 0.5f;
    const int md = (int)lrintf(mode) + 1;
    int stages = md - 2; if (stages < 1) stages = 1;
    gain = ((gain - 1.0f) / stages) + 1.0f;
    const float P = 1.618033988749894f, Q = 0.618033988749894f, R = 0.381966011250105f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float x = io[c] * P, over = 0.0f;
        for (int st = 0; st < stages; st++) {
          if (gain != 1.0f) x *= gain;
          if (st == 0) { over = fabsf(x) - P; if (over < 0.0f) over = 0.0f; }
          x = x > 4.0f ? 4.0f : (x < -4.0f ? -4.0f : x);
          float& ls = z.last[c][st];
          if (x - ls > Q) x = ls + Q;
          if (x - ls < -Q) x = ls - Q;
          if (z.wp[c][st]) { if (x < ls) ls = 1.0f + (x * R); else ls = Q + (ls * Q); }
          z.wp[c][st] = false;
          if (x > P) { z.wp[c][st] = true; x = 1.0f + (ls * R); }
          if (z.wn[c][st]) { if (x > ls) ls = -1.0f + (x * R); else ls = -Q + (ls * Q); }
          z.wn[c][st] = false;
          if (x < -P) { z.wn[c][st] = true; x = -1.0f + (ls * R); }
          z.inter[c][sp][st] = x;
          x = ls;
          for (int k = sp; k > 0; k--) z.inter[c][k - 1][st] = z.inter[c][k][st];
          ls = z.inter[c][0][st];
        }
        if (md == 2) x /= gain;
        if (md == 3) x = over;
        io[c] = x * ceil;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
