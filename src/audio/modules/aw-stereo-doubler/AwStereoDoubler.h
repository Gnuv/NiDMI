#pragma once
/* STEREODOUBLER (MESURES §426) — Airwindows' StereoDoubler (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: StereoDoubler: two pitch-shifting splicers, one per side, detuned in opposite directions — eight read
 * heads per side, each splice crossfaded where the waveforms match; Detune sets the spread.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwStereoDoubler {
  enum { P_DETUNE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[2][5001]; int gcount[2], lastcount[2], active[2], bestsplice[2], prevwidth;
    float tracking[2][8], temp[2][8], position[2][8], lastposition[2][8];
    float airPrev[2], airEven[2], airOdd[2]; bool flip;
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
    z.prevwidth = 643; z.bestsplice[0] = 4; z.bestsplice[1] = 4;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float detune = s->p[P_DETUNE]; (void)detune;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float trim = (detune * 2.0f) - 1.0f;
    trim *= fabsf(trim); trim /= 40.0f;
    float spd[2] = {trim + 1.0f, (-trim) + 1.0f};
    if (spd[0] < 0.0f) spd[0] = 0.0f; if (spd[1] < 0.0f) spd[1] = 0.0f;
    const int width = 2300;
    const float adjust = 1100.0f;
    const float wet = dry_wet;
    if (z.prevwidth != width) {
      for (int c = 0; c < 2; c++) {
        float* P = z.position[c];
        P[0] = 0; P[1] = (int)(width / 3); P[2] = (int)((width / 3) * 2); P[3] = (int)(width / 5);
        P[4] = (int)((width / 5) * 2); P[5] = (int)((width / 5) * 3); P[6] = (int)((width / 5) * 4); P[7] = (int)(width / 2);
      }
      z.prevwidth = width;
    }
    for (int c = 0; c < 2; c++) {
      if (fabsf(z.airEven[c]) < 1e-30f) z.airEven[c] = 0;
      if (fabsf(z.airOdd[c]) < 1e-30f) z.airOdd[c] = 0;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      const float dry[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float af = z.airPrev[c] - io[c];
        if (z.flip) { z.airEven[c] += af; z.airOdd[c] -= af; af = z.airEven[c]; }
        else { z.airOdd[c] += af; z.airEven[c] -= af; af = z.airOdd[c]; }
        z.airOdd[c] = (z.airOdd[c] - ((z.airOdd[c] - z.airEven[c]) / 256.0f)) / 1.0001f;
        z.airEven[c] = (z.airEven[c] - ((z.airEven[c] - z.airOdd[c]) / 256.0f)) / 1.0001f;
        z.airPrev[c] = io[c];
        io[c] += af;
      }
      z.flip = !z.flip;
      for (int c = 0; c < 2; c++) {
        float* P = z.position[c]; float* LP = z.lastposition[c]; float* T = z.tracking[c]; float* TM = z.temp[c]; float* B = z.buf[c];
        int& g = z.gcount[c]; int& lc = z.lastcount[c]; int& act = z.active[c]; int& best = z.bestsplice[c];
        g++;
        for (int k = 0; k < 8; k++) P[k] += spd[c];
        int gplus = g + (int)adjust, lastplus = lc + (int)adjust;
        if (gplus > width) gplus -= width;
        if (lastplus > width) lastplus -= width;
        if (T[act] == 0.0f) {
          float posplus = P[act] + adjust, lastposplus = LP[act] + adjust;
          if (posplus > width) posplus -= width;
          if (lastposplus > width) lastposplus -= width;
          if ((gplus > P[act]) && (lastplus < LP[act])) T[act] = 1.0f;
          if ((posplus > g) && (lastposplus < lc)) T[act] = 1.0f;
        }
        for (int k = 0; k < 8; k++) { if (P[k] > width) P[k] -= width; LP[k] = P[k]; }
        if (g < 0 || g > width) g -= width;
        lc = g;
        B[g + width] = B[g] = io[c];
        for (int k = 0; k < 8; k++) {
          const int base = (int)floorf(P[k]);
          const float fr = P[k] - base;
          float t = (B[base] * (1.0f - fr)) + B[base + 1] + (B[base + 2] * fr);
          t -= (((B[base] - B[base + 1]) - (B[base + 1] - B[base + 2])) / 50.0f);
          TM[k] = t * 0.5f;
        }
        float x;
        if (T[act] > 0.0f) {
          const float xf = sinf(T[best] * 1.57f);
          x = (TM[act] * xf) + (TM[best] * (1.0f - xf));
          for (int k = 0; k < 8; k++) {
            const float depth = 0.5f - fabsf(TM[act] - TM[k]);
            if ((depth > 0.0f) && (k != act)) { T[k] -= (depth / adjust); best = k; }
          }
          float bestyet = 1.0f;
          for (int k = 0; k < 8; k++) if ((T[k] < bestyet) && (k != act)) { best = k; bestyet = T[k]; }
          if (T[best] < 0.0f) { for (int k = 0; k < 8; k++) T[k] = 1.0f; act = best; T[act] = 0.0f; }
        } else x = TM[act];
        io[c] = (x * wet) + (dry[c] * (1.0f - wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
