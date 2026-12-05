#pragma once
/* CLOUDCOAT (MESURES §426) — Airwindows' CloudCoat (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: CloudCoat: a cloudy room — sixteen golden-ratio allpass lines in four Householder stages per side, the
 * feedback averaged and its sustain set by each line’s neighbour; one line softened. Seventeen rooms.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCloudCoat {
  enum { P_ROOM, P_SUSTAIN, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float b[2][20545]; int cn[2][16]; int sh[16]; float fb[2][4], avg[2][4]; float mulch[2]; float refs[2][5]; float tail[2]; int cycle; int prev; bool init;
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
  static inline void coatNetAp(float* b, const int* of, int* cn, const int* sh, const float* in4, float* h, int side) {
    // the same four stages, each line an allpass on the golden ratio
    const float phi = 0.618033988749894848f;
    for (int s = 0; s < 4; s++) {
      float w[4];
      if (s == 0) { for (int j = 0; j < 4; j++) w[j] = in4[j]; }
      else { const float e = -(h[0] + h[1] + h[2] + h[3]); for (int j = 0; j < 4; j++) w[j] = h[j] * 2.0f + e; }
      for (int j = 0; j < 4; j++) {
        const int k = side ? j * 4 + (3 - s) : s * 4 + j;
        int& c = cn[k];
        int n = c + 1; if (n > sh[k]) n -= sh[k] + 1;
        const float d = b[of[k] + n];
        const float o = w[j] - (d * phi);
        b[of[k] + c] = o;
        c++; if (c < 0 || c > sh[k]) c = 0;
        h[j] = (o * phi) + b[of[k] + c];
      }
    }
  }

  static inline void coatRefs(float* lr, int cycleEnd, float v) {
    // the straight-line steps between two reverb samples at 2x, 3x, 4x the base rate
    if (cycleEnd == 4) { lr[0] = lr[4]; lr[2] = (lr[0] + v) / 2; lr[1] = (lr[0] + lr[2]) / 2; lr[3] = (lr[2] + v) / 2; lr[4] = v; }
    if (cycleEnd == 3) { lr[0] = lr[3]; lr[2] = (lr[0] + lr[0] + v) / 3; lr[1] = (lr[0] + v + v) / 3; lr[3] = v; }
    if (cycleEnd == 2) { lr[0] = lr[2]; lr[1] = (lr[0] + v) / 2; lr[2] = v; }
    if (cycleEnd == 1) lr[0] = v;
  }
  static inline float coatSub(float* sub, float v, float subRate) {
    // four nonlinear subsonic followers; what they keep is taken away
    float s = v * subRate;
    for (int k = 0; k < 4; k++) {
      const float scale = 0.5f + fabsf(s * 0.5f);
      s = sub[k] + (sinf(sub[k] - s) * scale);
      sub[k] = s * scale;
    }
    if (s > 0.25f) s = 0.25f; if (s < -0.25f) s = -0.25f;
    return v - (s * 16.0f);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float room = s->p[P_ROOM]; (void)room;
    const float sustain = s->p[P_SUSTAIN]; (void)sustain;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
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
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    float gaintrim = 1.0f - (1.0f - sustain) * (1.0f - sustain);
    const float sus = gaintrim * 0.086f;
    gaintrim = 1.1f - gaintrim;
    const float outTrim = sqrtf(gaintrim);
    float wet = dry_wet * 2.0f, dry = 2.0f - wet;
    if (wet > 1.0f) wet = 1.0f; if (wet < 0.0f) wet = 0.0f;
    if (dry > 1.0f) dry = 1.0f; if (dry < 0.0f) dry = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      float o[2];
      z.cycle++;
      if (z.cycle == cycleEnd) {
        for (int c = 0; c < 2; c++) {
          float in4[4], h[4];
          const float v0 = io[c] / gaintrim;
          for (int j = 0; j < 4; j++) in4[j] = v0 + (z.fb[c][j] * (sus * fabsf(sinf(z.fb[c][(j + 1) & 3]))));
          coatNetAp(z.b[c], OF, z.cn[c], z.sh, in4, h, c);
          const float m = (h[0] + h[0] + h[0] + z.mulch[c]) * 0.25f;
          z.mulch[c] = h[0]; h[0] = m;
          const float e = -(h[0] + h[1] + h[2] + h[3]);
          for (int j = 0; j < 4; j++) {
            const float f = h[j] * 2.0f + e;
            z.fb[c][j] = (f + z.avg[c][j]) * 0.5f; z.avg[c][j] = f;
          }
          float v = (h[0] + h[1] + h[2] + h[3]) / 8.0f;
          if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
          coatRefs(z.refs[c], cycleEnd, v);
        }
        z.cycle = 0;
      }
      for (int c = 0; c < 2; c++) {
        float v = z.refs[c][z.cycle];
        if (cycleEnd > 1) { const float a = (v + z.tail[c]) * 0.5f; z.tail[c] = v; v = a; }
        v *= outTrim;
        o[c] = (v * wet) + (io[c] * dry);
      }
      l = o[0]; r = o[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
