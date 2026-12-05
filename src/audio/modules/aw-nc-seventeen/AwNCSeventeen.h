#pragma once
/* NCSEVENTEEN (MESURES §426) — Airwindows' NCSeventeen (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: NCSeventeen: loudness by saturation — lows and highs split, each slammed through a sine shaper whose
 * level sensing adds back a Chebyshev second harmonic, then the sum once more; Louder drives it, Output trims.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwNCSeventeen {
  enum { P_LOUDER, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA[2], iB[2], bass[2], treb[2], cheb[2]; bool flip;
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
  static inline float ncStage(float x, float& lev, float sb, float add, float mf, float lim) {
    float p2 = x * x; if (p2 > 1.0f) p2 = 1.0f;
    const float ch = 2.0f * p2 * lev;
    if (lev > 0.0f) lev -= sb;
    if (lev < 0.0f) lev += sb;
    float br = fabsf(x); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
    const float dist = x > 0.0f ? br : -br;
    float mi = x - dist, pl = x + dist;
    if (mi > mf) mi = mf; if (mi < -mf) mi = -mf;
    if (pl > mf) pl = mf; if (pl < -mf) pl = -mf;
    if (x > dist) lev += mi * add;
    if (x < -dist) lev -= pl * add;
    if (lev > 1.0f) lev = 1.0f; if (lev < -1.0f) lev = -1.0f;
    return dist / (1.0f + fabsf(lev * lim)) + ch;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float louder = s->p[P_LOUDER]; (void)louder;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float iirSB = 0.0004716f / overallscale, bassSB = 0.0002364f / overallscale, trebSB = 0.0005484f / overallscale;
    const float addBass = 0.000243f / overallscale, addTreb = 0.000407f / overallscale, addShort = 0.000326f / overallscale;
    const float gain = powf(10.0f, (louder * 24.0f) / 20.0f);
    const float outlevel = output;
    for (int c = 0; c < 2; c++) { if (fabsf(z.iA[c]) < 1e-30f) z.iA[c] = 0; if (fabsf(z.iB[c]) < 1e-30f) z.iB[c] = 0; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l * gain, r * gain};
      float lo[2];
      for (int c = 0; c < 2; c++) {
        if (z.flip) { z.iA[c] = (z.iA[c] * 0.9f) + (io[c] * 0.1f); lo[c] = z.iA[c]; }
        else { z.iB[c] = (z.iB[c] * 0.9f) + (io[c] * 0.1f); lo[c] = z.iB[c]; }
      }
      z.flip = !z.flip;
      for (int c = 0; c < 2; c++) {
        const float hi = io[c] - lo[c];
        float x = ncStage(lo[c], z.bass[c], bassSB, addBass, 0.972f, 0.39f) + ncStage(hi, z.treb[c], trebSB, addTreb, 0.972f, 0.6f);
        x = ncStage(x, z.cheb[c], iirSB, addShort, 0.975f, 0.36f);
        if (outlevel < 1.0f) x *= outlevel;
        if (x > 0.95f) x = 0.95f; if (x < -0.95f) x = -0.95f;
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
