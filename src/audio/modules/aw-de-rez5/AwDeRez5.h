#pragma once
/* DEREZ5 (MESURES §426) — Airwindows' DeRez5 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DeRez5: a sample-rate crusher that follows the waveform — the hold lasts as long as the signal keeps its
 * direction (Trim), linear or square steps; Bright and Bassis are Bezier-undersampled lowpass and low cut,
 * placed before and after the crush.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeRez5 {
  enum { P_DEREZ, P_TRIM, P_SQUARE, P_BRIGHT, P_BASSIS, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hm[2][2][4], hc[2], lm[2][2][4], lc[2]; float pc[2], pa[2], pb[2], sd[2]; float last[2], dir[2]; bool up[2], init;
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
  static inline float drz5Bez(float (*m)[4], float& cyc, float* io, float step, float trim, float gainIn) {
    cyc += step;
    for (int c = 0; c < 2; c++) m[c][0] += io[c] * gainIn * step;
    if (cyc > trim) {
      for (int c = 0; c < 2; c++) { m[c][3] = m[c][2]; m[c][2] = m[c][1]; m[c][1] = m[c][0] * (0.5f - (step * 0.082f)); m[c][0] = 0.0f; }
      cyc = 0.0f;
    }
    return cyc;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float derez = s->p[P_DEREZ]; (void)derez;
    const float trim = s->p[P_TRIM]; (void)trim;
    const float square = s->p[P_SQUARE]; (void)square;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    const float bassis = s->p[P_BASSIS]; (void)bassis;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float applyDerez = 1.0f - powf(derez, 2.0f + overallscale);
    const float trimDerez = (1.0f - trim) * 16.0f * overallscale;
    const float sq = 1.0f - (square * square * square);
    float brightBez = (1.0f - (bright * bright)) * 4.0f * overallscale;
    int stepped = 999999;
    if (brightBez > 1.0f) { stepped = (int)brightBez; brightBez = 0.99999999f / stepped; } else brightBez = 1.1f;
    const float brightTrim = 1.0f - (brightBez * ((float)stepped / (stepped + 1.0f)));
    const float b2 = bassis * bassis;
    float bassisBez = (b2 * b2 * 0.25f) / overallscale;
    stepped = 999999; if (bassisBez > 0.000001f) stepped = (int)(1.0f / bassisBez);
    if (bassisBez > 0.0f) bassisBez = 0.99999999f / stepped;
    const float bassisTrim = 1.0f - (bassisBez * ((float)stepped / (stepped + 1.0f)));
    if (!z.init) { z.sd[0] = z.sd[1] = 1.0f; z.dir[0] = z.dir[1] = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        if ((io[c] > z.last[c]) == z.up[c]) z.dir[c] += applyDerez + trimDerez;
        else z.dir[c] = trimDerez + 1.0f;
        z.up[c] = io[c] > z.last[c]; z.last[c] = io[c];
      }
      for (int st = 0; st < 2; st++) {
        if (brightBez < 1.0f) {
          const float X = drz5Bez(z.hm[st], z.hc[st], io, brightBez, brightTrim, st == 0 ? 0.5f : 1.0f);
          for (int c = 0; c < 2; c++) {
            const float* m = z.hm[st][c];
            io[c] = (m[2] + (m[3] * (1.0f - X) * (1.0f - X)) + (m[2] * 2.0f * (1.0f - X) * X) + (m[1] * X * X)) / brightTrim;
          }
        }
        if (bassisBez > 0.0f) {
          const float X = drz5Bez(z.lm[st], z.lc[st], io, bassisBez, bassisTrim, 1.0f);
          for (int c = 0; c < 2; c++) {
            const float* m = z.lm[st][c];
            io[c] -= (m[2] + (m[3] * (1.0f - X) * (1.0f - X))) * 0.5f;
            io[c] -= ((m[2] * 2.0f * (1.0f - X) * X) + (m[1] * X * X)) * 0.5f;
            io[c] /= bassisTrim;
          }
        }
        if (st == 0 && applyDerez + trimDerez > 0.0f) {
          for (int c = 0; c < 2; c++) {
            z.pc[c] += z.sd[c];
            if (z.pc[c] > 0.9999999f) {
              z.pa[c] = z.pb[c]; z.pb[c] = io[c]; z.pc[c] = 0.0f;
              int stp = 999999;
              if (applyDerez < 0.999999f) stp = (int)(1.0f / (1.0f - applyDerez));
              if (stp > z.dir[c]) stp = (int)z.dir[c];
              if (stp < 1) stp = 1;
              z.sd[c] = 0.99999999f / stp;
            }
            io[c] = z.sd[c] > 0.0f ? z.pa[c] + ((z.pb[c] - z.pa[c]) * (z.pc[c] * sq)) : 0.0f;
          }
        }
      }
      l = io[0] * output; r = io[1] * output;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
