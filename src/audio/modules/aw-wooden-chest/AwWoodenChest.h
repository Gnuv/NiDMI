#pragma once
/* WOODENCHEST (MESURES §426) — Airwindows' WoodenChest (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: WoodenChest: the resonance of a small wooden box — sixteen short delay lines in four Householder
 * stages, the two sides crossed, seventeen boxes.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwWoodenChest {
  enum { P_BOX, P_RESO, P_DEPTH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][6094]; int cn[2][16]; int sh[16]; float fb[2][4]; float bz[2][4]; float cyc; int prev; bool init;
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
      {350,10,21,76,80,72,40,108,83,7,47,33,38,65,29,5},
      {4,134,90,29,70,71,23,22,96,135,115,23,390,59,9,26},
      {51,131,80,6,95,414,88,40,113,19,65,47,15,131,33,7},
      {75,44,164,95,26,123,115,69,386,57,8,90,28,32,4,37},
      {17,269,291,29,31,37,41,47,19,28,12,5,16,33,5,244},
      {17,19,16,29,31,37,281,3,24,53,300,5,67,49,3,265},
      {17,19,285,16,30,37,41,5,3,53,59,11,281,9,5,254},
      {39,30,41,256,50,15,3,19,41,64,272,300,252,27,68,297},
      {255,235,271,94,58,21,18,36,29,251,25,32,273,19,62,47},
      {320,39,342,29,292,306,53,13,349,354,46,8,72,78,52,41},
      {48,323,49,358,93,39,15,7,19,341,23,59,357,353,12,345},
      {350,343,22,384,29,42,5,44,394,400,4,380,115,30,11,172},
      {380,15,370,349,363,61,343,26,24,35,47,38,99,101,382,19},
      {27,339,17,44,27,332,32,29,379,356,342,63,29,111,62,28},
      {35,34,287,65,141,368,366,318,69,356,360,48,80,64,18,13},
      {44,41,35,52,352,53,328,378,88,15,71,384,380,27,376,87},
      {81,34,38,69,10,35,19,22,401,372,153,382,391,352,26,55}};
    static const int OF[16] = {0,385,733,1108,1497,1865,2284,2655,3038,3444,3849,4214,4603,4999,5357,5744};
    const int rsel = (int)(box / 16.0f * 16.999f);
    if (!z.init || rsel != z.prev) {
      for (int c = 0; c < 2; c++) for (int k = 0; k < 6094; k++) z.b[c][k] = 0.0f;
      for (int c = 0; c < 2; c++) for (int k = 0; k < 16; k++) z.cn[c][k] = 1;
      for (int k = 0; k < 16; k++) z.sh[k] = SH[rsel][k];
      z.prev = rsel; z.init = true;
    }
    const float rg = (1.0f - (1.0f - reso) * (1.0f - reso)) * 0.04f;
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
      z.bz[0][3] += l * derez;
      z.bz[1][3] += r * derez;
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
        for (int j = 0; j < 4; j++) { z.fb[0][j] = hr[j] * 2.0f + er; z.fb[1][j] = hl[j] * 2.0f + el; }
        const float ol = (hl[0] + hl[1] + hl[2] + hl[3]) * 0.0625f, orr = (hr[0] + hr[1] + hr[2] + hr[3]) * 0.0625f;
        z.bz[0][2] = z.bz[0][1]; z.bz[0][1] = z.bz[0][0]; z.bz[0][0] = ol; z.bz[0][3] = 0.0f;
        z.bz[1][2] = z.bz[1][1]; z.bz[1][1] = z.bz[1][0]; z.bz[1][0] = orr; z.bz[1][3] = 0.0f;
      }
      const float X = z.cyc * bezTrim;
      float o[2];
      for (int c = 0; c < 2; c++) {
        const float CB = (z.bz[c][2] * (1.0f - X)) + (z.bz[c][1] * X);
        const float BA = (z.bz[c][1] * (1.0f - X)) + (z.bz[c][0] * X);
        o[c] = (z.bz[c][1] + (CB * (1.0f - X)) + (BA * X)) * 0.25f;
      }
      l = (o[0] * wet) + (dryL * (1.0f - wet));
      r = (o[1] * wet) + (dryR * (1.0f - wet));
      out[0][i] = l; out[1][i] = r;
    }
  }
};
