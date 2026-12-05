#pragma once
/* ECHOJAM (MESURES §426) — Airwindows' Echojam (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Echojam: a reverb of sixteen delay lines in four Householder stages, the two sides crossed,
 * seventeen arena-sized rooms, run below the sample rate (Speed) and joined back by Bezier curves.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwEchojam {
  enum { P_ROOM, P_REGEN, P_SPEED, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][111750]; int cn[2][16]; int sh[16]; float fb[2][4]; float bz[2][4]; float cyc; int prev; bool init;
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
    const float room = s->p[P_ROOM]; (void)room;
    const float regen = s->p[P_REGEN]; (void)regen;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static const int SH[17][16] = {
      {17,19,23,29,19,106,41,6361,47,53,59,61,67,5824,6257,653},
      {17,7450,1692,29,64,37,41,43,47,4838,776,61,67,6307,1158,79},
      {17,19,23,29,6111,6237,41,5973,47,53,59,768,67,71,73,6822},
      {17,19,23,29,5841,37,41,43,794,53,59,6160,7230,71,73,6473},
      {17,3,6854,6650,31,6854,41,765,47,53,59,61,67,71,73,809},
      {756,19,6998,29,31,37,6808,43,47,53,59,61,6978,71,269,79},
      {5824,652,739,6086,31,37,41,6852,47,75,59,61,67,71,73,6589},
      {17,19,6906,29,6361,37,6098,43,47,53,59,765,67,71,6133,79},
      {6617,19,315,29,31,5982,41,676,47,53,7069,61,67,71,73,79},
      {17,19,6171,29,31,37,41,43,7355,53,906,61,7307,71,1911,79},
      {744,649,433,29,31,37,41,6974,47,53,59,61,7203,71,6478,79},
      {848,19,23,29,7136,7187,41,43,726,53,59,7175,67,71,73,79},
      {17,19,23,6428,31,7198,7253,7087,47,53,59,878,67,71,13,79},
      {962,19,23,29,31,37,41,7221,47,53,59,6437,67,71,7104,79},
      {17,19,4995,29,20,37,41,5153,47,53,5325,61,67,71,958,7443},
      {17,19,23,5994,5965,37,41,6324,47,664,59,61,5693,71,73,79},
      {6654,19,23,29,31,37,41,43,47,21,59,740,67,6819,6662,79}};
    static const int OF[16] = {0,6659,14114,21117,27772,34913,42116,49374,56600,63960,68803,75877,83057,90369,97193,104302};
    const int rsel = (int)(room / 16.0f * 16.999f);
    if (!z.init || rsel != z.prev) {
      for (int c = 0; c < 2; c++) for (int k = 0; k < 111750; k++) z.b[c][k] = 0.0f;
      for (int c = 0; c < 2; c++) for (int k = 0; k < 16; k++) z.cn[c][k] = 1;
      for (int k = 0; k < 16; k++) z.sh[k] = SH[rsel][k];
      z.prev = rsel; z.init = true;
    }
    const float rg = (1.0f - (1.0f - regen) * (1.0f - regen)) * 0.0625f;
    float derez = powf(speed, overallscale);
    if (derez < 0.0001f) derez = 0.0001f; if (derez > 1.0f) derez = 1.0f;
    const int bezFraction = (int)(1.0f / derez);
    float bezTrim = (float)bezFraction / (bezFraction + 1.0f);
    derez = 1.0f / bezFraction;
    bezTrim = 1.0f - (derez * bezTrim);
    const float wet = 1.0f - (1.0f - dry_wet) * (1.0f - dry_wet);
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
        o[c] = (z.bz[c][1] + (CB * (1.0f - X)) + (BA * X)) * 0.125f;
      }
      l = (o[0] * wet) + (dryL * (1.0f - wet));
      r = (o[1] * wet) + (dryR * (1.0f - wet));
      out[0][i] = l; out[1][i] = r;
    }
  }
};
