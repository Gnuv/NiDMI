#pragma once
/* CREAMCOAT (MESURES §426) — Airwindows' CreamCoat (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: CreamCoat: a creamy room — CrunchCoat’s sixteen lines in four Householder stages per side, fed through a
 * predelay, run below the sample rate (DeRez) and joined back by Bezier curves. Seventeen rooms.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCreamCoat {
  enum { P_ROOM, P_REGEN, P_DEREZ, P_PREDELAY, P_WETNESS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][20545]; float pd[2][15005]; int cn[2][16]; int sh[16]; float fb[2][4]; int cz; float bz[2][3]; float inPrev[2], unIn[2], samp[2]; float cyc; int prev; bool init;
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
  static inline void coatNet(float* b, const int* of, int* cn, const int* sh, const float* in4, float* h, int side) {
    // four Householder stages of four delay lines; side 0 runs A-D, E-H, I-L, M-P, side 1 the transposed order
    for (int s = 0; s < 4; s++) {
      float w[4];
      if (s == 0) { for (int j = 0; j < 4; j++) w[j] = in4[j]; }
      else { const float e = -(h[0] + h[1] + h[2] + h[3]); for (int j = 0; j < 4; j++) w[j] = h[j] * 2.0f + e; }
      for (int j = 0; j < 4; j++) {
        const int k = side ? j * 4 + (3 - s) : s * 4 + j;
        int& c = cn[k];
        b[of[k] + c] = w[j];
        c++; if (c < 0 || c > sh[k]) c = 0;
        h[j] = b[of[k] + c];
      }
    }
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float room = s->p[P_ROOM]; (void)room;
    const float regen = s->p[P_REGEN]; (void)regen;
    const float derez = s->p[P_DEREZ]; (void)derez;
    const float predelay = s->p[P_PREDELAY]; (void)predelay;
    const float wetness = s->p[P_WETNESS]; (void)wetness;
    static const int SH[17][16] = {
      {65,124,83,180,200,291,108,189,73,410,479,310,11,928,23,654},
      {114,205,498,195,205,318,143,254,64,721,512,324,11,782,26,394},
      {118,272,292,145,200,241,204,504,50,678,424,412,11,1124,47,766},
      {19,474,301,275,260,321,371,571,50,410,697,414,11,986,47,522},
      {112,387,452,289,173,476,321,593,73,343,829,91,11,1055,43,862},
      {60,368,295,272,210,284,326,830,125,236,737,486,11,1178,75,902},
      {73,311,472,251,134,509,393,591,124,1070,340,525,11,1367,75,816},
      {159,518,514,165,275,494,296,667,75,1101,116,414,11,1261,79,998},
      {41,741,274,59,306,332,291,767,42,881,959,422,11,1237,45,958},
      {251,437,783,189,130,272,244,761,128,1190,320,491,11,1409,58,455},
      {316,510,1087,349,359,74,79,1269,34,693,749,511,11,1751,93,403},
      {254,651,845,316,373,267,182,857,215,1535,1127,315,11,1649,97,829},
      {113,101,673,357,340,229,278,1008,265,1890,155,267,11,2233,116,600},
      {218,1058,862,505,297,580,532,1387,120,576,1409,473,11,1991,76,685},
      {78,760,982,528,445,1128,130,708,22,2144,354,1169,11,2782,58,1515},
      {330,107,1110,371,620,143,1014,1763,184,2068,1406,595,11,2639,33,1594},
      {336,1660,386,623,693,1079,891,1574,24,2641,1239,775,11,3104,55,2366}};
    static const int OF[16] = {0,355,2070,3685,4525,5230,6495,7610,9383,9668,12318,13733,14913,14930,18045,18170};
    const int rsel = (int)(room / 16.0f * 16.999f);
    if (!z.init || rsel != z.prev) {
      for (int c = 0; c < 2; c++) for (int k = 0; k < 20545; k++) z.b[c][k] = 0.0f;
      for (int c = 0; c < 2; c++) for (int k = 0; k < 16; k++) z.cn[c][k] = 1;
      for (int k = 0; k < 16; k++) z.sh[k] = SH[rsel][k];
      z.prev = rsel; z.init = true;
    }
    const float rg = (1.0f - (1.0f - regen) * (1.0f - regen)) * 0.0625f;
    float dz = derez / overallscale;
    if (dz < 0.0005f) dz = 0.0005f; if (dz > 1.0f) dz = 1.0f;
    dz = 1.0f / (float)((int)(1.0f / dz));
    const int adjPredelay = (int)(15000.0f * predelay * dz);
    float wet = wetness * 2.0f, dry = 2.0f - wet;
    if (wet > 1.0f) wet = 1.0f; else wet *= wet;
    if (wet < 0.0f) wet = 0.0f;
    if (dry > 1.0f) dry = 1.0f; if (dry < 0.0f) dry = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      z.cyc += dz;
      for (int c = 0; c < 2; c++) { z.samp[c] += (io[c] + z.inPrev[c]) * dz; z.inPrev[c] = io[c]; }
      if (z.cyc > 1.0f) {
        z.cyc = 0.0f;
        z.pd[0][z.cz] = z.samp[0]; z.pd[1][z.cz] = z.samp[1];
        z.cz++; if (z.cz < 0 || z.cz > adjPredelay) z.cz = 0;
        for (int c = 0; c < 2; c++) {
          const float sv = z.pd[c][z.cz];
          float in4[4], h[4];
          for (int j = 0; j < 4; j++) in4[j] = (sv + z.unIn[c]) + (z.fb[c][j] * rg);
          z.unIn[c] = sv;
          coatNet(z.b[c], OF, z.cn[c], z.sh, in4, h, c);
          const float e = -(h[0] + h[1] + h[2] + h[3]);
          for (int j = 0; j < 4; j++) z.fb[c][j] = h[j] * 2.0f + e;
          z.bz[c][2] = z.bz[c][1]; z.bz[c][1] = z.bz[c][0]; z.bz[c][0] = (h[0] + h[1] + h[2] + h[3]) / 32.0f;
          z.samp[c] = 0.0f;
        }
      }
      const float X = z.cyc;
      float o[2];
      for (int c = 0; c < 2; c++) {
        const float CB = (z.bz[c][2] * (1.0f - X)) + (z.bz[c][1] * X);
        const float BA = (z.bz[c][1] * (1.0f - X)) + (z.bz[c][0] * X);
        float v = (z.bz[c][1] + (CB * (1.0f - X)) + (BA * X)) * 0.125f;
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        o[c] = (v * wet) + (io[c] * dry);
      }
      l = o[0]; r = o[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
