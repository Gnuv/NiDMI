#pragma once
/* WOODENBOX (MESURES §426) — Airwindows' WoodenBox (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: WoodenBox: a small wooden box as two mono resonators — each side through its own sixteen short delay
 * lines in four Householder stages, seventeen boxes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwWoodenBox {
  enum { P_BOX, P_RESO, P_DEPTH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][3372]; int cn[2][16]; int sh[16]; float fb[2][4]; float bz[2][4]; float cyc; int prev; bool init;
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
    const float box = s->p[P_BOX]; (void)box;
    const float reso = s->p[P_RESO]; (void)reso;
    const float depth = s->p[P_DEPTH]; (void)depth;
    static const int SH[17][16] = {
      {17,10,23,3,8,7,41,6,3,6,59,61,4,71,5,4},
      {12,19,89,25,92,8,41,11,80,27,6,4,3,21,7,63},
      {35,19,5,7,15,7,41,191,177,3,6,22,23,118,4,79},
      {17,19,105,135,31,86,41,16,3,16,6,151,147,26,3,10},
      {134,13,26,10,34,24,4,60,88,9,155,11,3,18,9,161},
      {17,82,23,29,133,3,41,27,10,177,6,37,14,145,4,9},
      {31,19,3,29,196,11,10,65,21,3,148,4,26,7,161,155},
      {17,8,3,37,3,19,41,15,7,197,178,22,26,97,16,156},
      {17,3,8,29,39,156,7,43,101,8,15,169,67,39,154,4},
      {18,19,23,5,176,3,41,147,7,148,5,15,10,30,119,19},
      {173,19,23,27,8,37,7,202,8,13,3,174,67,21,73,14},
      {17,19,23,25,19,145,9,43,47,203,18,180,226,3,73,12},
      {17,19,23,3,3,20,203,99,207,15,10,61,20,174,33,77},
      {17,19,23,29,3,210,183,43,13,12,26,220,67,235,11,23},
      {17,3,21,191,31,10,41,218,15,6,111,29,129,206,4,7},
      {17,25,240,29,4,18,41,43,29,28,250,12,261,9,5,79},
      {5,3,23,29,3,257,199,252,132,18,11,6,30,27,7,8}};
    static const int OF[16] = {0,178,265,510,706,907,1169,1377,1634,1846,2054,2309,2534,2800,3040,3206};
    const int rsel = (int)(box / 16.0f * 16.999f);
    if (!z.init || rsel != z.prev) {
      for (int c = 0; c < 2; c++) for (int k = 0; k < 3372; k++) z.b[c][k] = 0.0f;
      for (int c = 0; c < 2; c++) for (int k = 0; k < 16; k++) z.cn[c][k] = 1;
      for (int k = 0; k < 16; k++) z.sh[k] = SH[rsel][k];
      z.prev = rsel; z.init = true;
    }
    const float rg = (1.0f - (1.0f - reso) * (1.0f - reso)) * 0.0336f;
    float derez = 1.0f / overallscale;
    if (derez < 0.0001f) derez = 0.0001f; if (derez > 1.0f) derez = 1.0f;
    const int bezFraction = (int)(1.0f / derez);
    float bezTrim = (float)bezFraction / (bezFraction + 1.0f);
    derez = 1.0f / bezFraction;
    bezTrim = 1.0f - (derez * bezTrim);
    const float wet = 1.0f - (1.0f - depth) * (1.0f - depth);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      z.cyc += derez;
      z.bz[0][3] += r * derez;
      z.bz[1][3] += l * derez;
      if (z.cyc > 1.0f) {
        z.cyc = 0.0f;
        float hl[4], hr[4];
        for (int s = 0; s < 4; s++) {
          float wl[4], wr[4];
          if (s == 0) {
            for (int j = 0; j < 4; j++) { wl[j] = z.fb[0][j] * rg + z.bz[0][3]; wr[j] = z.fb[1][j] * rg + z.bz[1][3]; }
          } else {
            const float el = -(hl[0] + hl[1] + hl[2] + hl[3]), er = -(hr[0] + hr[1] + hr[2] + hr[3]);
            for (int j = 0; j < 4; j++) { wl[j] = hl[j] * 2.0f + el; wr[j] = hr[j] * 2.0f + er; }
          }
          for (int j = 0; j < 4; j++) {
            const int kl = s * 4 + j, kr = j * 4 + (3 - s);
            int& cl = z.cn[0][kl]; int& cr = z.cn[1][kr];
            z.b[0][OF[kl] + cl] = wl[j]; z.b[1][OF[kr] + cr] = wr[j];
            cl++; cr++;
            if (cl > z.sh[kl]) cl = 0;
            if (cr > z.sh[kr]) cr = 0;
            hl[j] = z.b[0][OF[kl] + cl]; hr[j] = z.b[1][OF[kr] + cr];
          }
        }
        const float el = -(hl[0] + hl[1] + hl[2] + hl[3]), er = -(hr[0] + hr[1] + hr[2] + hr[3]);
        for (int j = 0; j < 4; j++) { z.fb[0][j] = hl[j] * 2.0f + el; z.fb[1][j] = hr[j] * 2.0f + er; }
        const float ol = (hl[0] + hl[1] + hl[2] + hl[3]) * 0.125f, orr = (hr[0] + hr[1] + hr[2] + hr[3]) * 0.125f;
        z.bz[0][2] = z.bz[0][1]; z.bz[0][1] = z.bz[0][0]; z.bz[0][0] = orr; z.bz[0][3] = 0.0f;
        z.bz[1][2] = z.bz[1][1]; z.bz[1][1] = z.bz[1][0]; z.bz[1][0] = ol; z.bz[1][3] = 0.0f;
      }
      const float X = z.cyc * bezTrim;
      float o[2];
      for (int c = 0; c < 2; c++) {
        const float CB = (z.bz[c][2] * (1.0f - X)) + (z.bz[c][1] * X);
        const float BA = (z.bz[c][1] * (1.0f - X)) + (z.bz[c][0] * X);
        o[c] = (z.bz[c][1] + (CB * (1.0f - X)) + (BA * X)) * 0.125f;
      }
      l = (o[0] * wet) + (dryL * (1.0f - wet));
      r = (o[1] * wet) + (dryR * (1.0f - wet));
      out[0][i] = l; out[1][i] = r;
    }
  }
};
