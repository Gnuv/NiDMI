#pragma once
/* GALACTIC3 (MESURES §426) — Airwindows' Galactic3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Galactic3: a huge, dark stereo reverb — a slow chorus of drifting delay first, then three stages of four
 * Householder-mixed delay lines (the last stage feeding the first, crossed between sides), run at a reduced rate (Derez) and
 * rebuilt by a Bezier curve, lowpassed before and after.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGalactic3 {
  enum { P_REPLACE, P_BRIGHT, P_DETUNE, P_DEREZ, P_BIGNESS, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float a[2][62920]; float m[2][260]; int cnt[12]; int cm; float fb[2][4]; float iA[2], iB[2]; float ref[2][5]; float bc, bs[2], bin[2], bun[2], bz[2][3]; float vib, oldfpd; uint32_t seed; bool init;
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
    const float replace = s->p[P_REPLACE]; (void)replace;
    const float bright = s->p[P_BRIGHT]; (void)bright;
    const float detune = s->p[P_DETUNE]; (void)detune;
    const float derez = s->p[P_DEREZ]; (void)derez;
    const float bigness = s->p[P_BIGNESS]; (void)bigness;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static const int OFF[12] = {0, 6480, 10140, 11860, 12540, 22240, 28240, 30560, 31500, 46720, 55180, 59720};
    static const float BASE[12] = {3407, 1823, 859, 331, 4801, 2909, 1153, 461, 7607, 4217, 2269, 1597};
    float dz = derez / overallscale;
    if (dz < 0.0005f) dz = 0.0005f; if (dz > 1.0f) dz = 1.0f;
    dz = 1.0f / (float)((int)(1.0f / dz));
    const float regen = 0.0625f + ((1.0f - replace) * 0.0625f);
    const float attenuate = (1.0f - (regen / 0.125f)) * 1.333f;
    const float lpb = 1.00001f - (1.0f - bright);
    const float lowpass = (lpb * lpb) / sqrtf(overallscale);
    const float drift = detune * detune * detune * 0.001f;
    const float size = (bigness * 1.77f) + 0.1f;
    const float iw = 1.0f - dry_wet;
    const float wet = 1.0f - (iw * iw * iw);
    int dl[12];
    for (int k = 0; k < 12; k++) dl[k] = (int)(BASE[k] * size);
    const int delayM = 256;
    if (!z.init) {
      for (int k = 0; k < 12; k++) z.cnt[k] = 1;
      z.cm = 1; z.vib = 3.0f; z.oldfpd = 429496.7295f; z.seed = 0x9E3779B9u; z.init = true;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryl = l, dryr = r;
      z.vib += z.oldfpd * drift;
      if (z.vib > 6.283185307f) {
        z.vib = 0.0f;
        z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
        z.oldfpd = 0.4294967295f + ((float)z.seed * 0.0000000000618f);
      }
      z.m[0][z.cm] = l * attenuate; z.m[1][z.cm] = r * attenuate;
      z.cm++; if (z.cm < 0 || z.cm > delayM) z.cm = 0;
      float in2[2];
      for (int c = 0; c < 2; c++) {
        const float off = (sinf(z.vib + (c ? 1.5707963268f : 0.0f)) + 1.0f) * 127.0f;
        const int w = z.cm + (int)off;
        const float fr = off - floorf(off);
        const float* mm = z.m[c];
        float v = mm[w - (w > delayM ? delayM + 1 : 0)] * (1.0f - fr);
        v += mm[w + 1 - (w + 1 > delayM ? delayM + 1 : 0)] * fr;
        z.iA[c] = (z.iA[c] * (1.0f - lowpass)) + (v * lowpass);
        in2[c] = z.iA[c];
      }
      z.bc += dz;
      for (int c = 0; c < 2; c++) { z.bs[c] += (in2[c] + z.bin[c]) * dz; z.bin[c] = in2[c]; }
      if (z.bc > 1.0f) {
        z.bc = 0.0f;
        float o[2][4];
        for (int c = 0; c < 2; c++) {
          const float x = z.bs[c] + z.bun[c];
          for (int k = 0; k < 4; k++) z.a[c][OFF[k] + z.cnt[k]] = x + (z.fb[1 - c][k] * regen);
          z.bun[c] = z.bs[c];
        }
        for (int st = 0; st < 3; st++) {
          const int b = st * 4;
          for (int k = 0; k < 4; k++) { z.cnt[b + k]++; if (z.cnt[b + k] < 0 || z.cnt[b + k] > dl[b + k]) z.cnt[b + k] = 0; }
          for (int c = 0; c < 2; c++) {
            for (int k = 0; k < 4; k++) o[c][k] = z.a[c][OFF[b + k] + z.cnt[b + k]];
            const float sum = o[c][0] + o[c][1] + o[c][2] + o[c][3];
            for (int k = 0; k < 4; k++) {
              const float h = o[c][k] - (sum - o[c][k]);
              if (st < 2) z.a[c][OFF[b + 4 + k] + z.cnt[b + 4 + k]] = h; else z.fb[c][k] = h;
            }
          }
        }
        for (int c = 0; c < 2; c++) {
          z.bz[c][2] = z.bz[c][1]; z.bz[c][1] = z.bz[c][0];
          z.bz[c][0] = (o[c][0] + o[c][1] + o[c][2] + o[c][3]) / 8.0f;
          z.bs[c] = 0.0f;
        }
      }
      for (int c = 0; c < 2; c++) {
        const float X = z.bc, *q = z.bz[c];
        const float CB = (q[2] * (1.0f - X)) + (q[1] * X);
        const float BA = (q[1] * (1.0f - X)) + (q[0] * X);
        z.ref[c][0] = (q[1] + (CB * (1.0f - X)) + (BA * X)) * 0.125f;
      }
      float outv[2];
      for (int c = 0; c < 2; c++) {
        z.iB[c] = (z.iB[c] * (1.0f - lowpass)) + (z.ref[c][0] * lowpass);
        outv[c] = z.iB[c];
      }
      if (wet < 1.0f) { outv[0] = (outv[0] * wet) + (dryl * (1.0f - wet)); outv[1] = (outv[1] * wet) + (dryr * (1.0f - wet)); }
      l = outv[0]; r = outv[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
