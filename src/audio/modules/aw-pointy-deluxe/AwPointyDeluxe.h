#pragma once
/* POINTYDELUXE (MESURES §426) — Airwindows' PointyDeluxe (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PointyDeluxe: the same twelve-band voicing as ChimeyDeluxe, its stages (up to eleven, as many as the loudest band
 * asks) each driven into a cubic soft clip — a pointy, gainy amp —, ClipOnly2 at the end. Heavy.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPointyDeluxe {
  enum { P_HELL, P_FIZZ, P_PICK, P_SATAN, P_DANGER, P_CRITICAL, P_H_MEAT, P_L_MEAT, P_SWING, P_RARELY, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float aS[2][11][12], aA[2][11][12]; float last[2], inter[2][17]; bool wp[2], wn[2];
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
  static inline float fmx(float a, float b) { return a > b ? a : b; }
  static inline float fmn(float a, float b) { return a < b ? a : b; }
  // ClipOnly2, one channel: a clipper that only acts on the samples that clip, with the latency of one 44.1 kHz sample.
  static inline float clipOnly2(float v, float& last, float* inter, bool& pos, bool& neg, int spacing) {
    if (v > 4.0f) v = 4.0f; if (v < -4.0f) v = -4.0f;
    if (pos) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
    pos = false;
    if (v > 0.9549925859f) { pos = true; v = 0.7058208f + (last * 0.2609148f); }
    if (neg) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
    neg = false;
    if (v < -0.9549925859f) { neg = true; v = -0.7058208f + (last * 0.2609148f); }
    inter[spacing] = v;
    v = last;
    for (int x = spacing; x > 0; x--) inter[x - 1] = inter[x];
    last = inter[0];
    return v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float hell = s->p[P_HELL]; (void)hell;
    const float fizz = s->p[P_FIZZ]; (void)fizz;
    const float pick = s->p[P_PICK]; (void)pick;
    const float satan = s->p[P_SATAN]; (void)satan;
    const float danger = s->p[P_DANGER]; (void)danger;
    const float critical = s->p[P_CRITICAL]; (void)critical;
    const float h_meat = s->p[P_H_MEAT]; (void)h_meat;
    const float l_meat = s->p[P_L_MEAT]; (void)l_meat;
    const float swing = s->p[P_SWING]; (void)swing;
    const float rarely = s->p[P_RARELY]; (void)rarely;
    const float ctl[10] = {hell, fizz, pick, satan, danger, critical, h_meat, l_meat, swing, rarely};
    float g[13]; float drive = 1.0f, pad = 1.0f;
    for (int i = 0; i < 10; i++) { g[i + 1] = sqrtf(ctl[i] * 2.0f); if (pad > g[i + 1]) pad = g[i + 1]; if (drive < g[i + 1]) drive = g[i + 1]; }
    g[0] = (1.0f + g[1]) * 0.5f; if (g[0] > g[1]) g[0] = g[1];
    g[11] = 1.0f; g[12] = 1.0f;
    pad = sqrtf(pad);
    int poles = (int)(drive * 11.0f); if (poles > 11) poles = 11;
    const float tune = 0.618f + (overallscale * 0.0055f);
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float fr0 = (0.92f / overallscale) + (overallscale * 0.01f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        for (int x = 0; x < poles; x++) {
          float fr = fr0, band = v; v = 0.0f;
          for (int y = 0; y < 12; y++) {
            float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
            A = (A * (1.0f - fr)) + ((band - S) * fr);
            const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            v += (tmp - band) * g[y];
            fr *= tune;
          }
          v += band;
          v *= drive;
          const float a = fabsf(v) * 0.654f;
          v -= fmn(fmx(v * a * a, -1.0f), 1.0f);
        }
        if (pad < 1.0f) v *= pad;
        io[c] = clipOnly2(v, z.last[c], z.inter[c], z.wp[c], z.wn[c], spacing);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
