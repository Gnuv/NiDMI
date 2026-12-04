#pragma once
/* CHIMEYGUITAR2 (MESURES §426) — Airwindows' ChimeyGuitar2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ChimeyGuitar2: ChimeyGuitar with a mu compressor after each stage instead of the Bézier one (« Vitesse » its
 * speed, « Compression » its threshold and the number of stages), a sine clip at ±π/2 before the speaker. Heavy.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChimeyGuitar2 {
  enum { P_COMPRESS, P_PRESENCE, P_HIGH, P_MID, P_LOW, P_SUB, P_H_SPK, P_L_SPK, P_SPEED, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float aS[2][20][9], aA[2][20][9]; float bP[2][36], bA[2][36], hP[2][36], hA[2][36]; float mc[2], ms[2]; bool init;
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
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float compress = s->p[P_COMPRESS]; (void)compress;
    const float presence = s->p[P_PRESENCE]; (void)presence;
    const float high = s->p[P_HIGH]; (void)high;
    const float mid = s->p[P_MID]; (void)mid;
    const float low = s->p[P_LOW]; (void)low;
    const float sub = s->p[P_SUB]; (void)sub;
    const float h_spk = s->p[P_H_SPK]; (void)h_spk;
    const float l_spk = s->p[P_L_SPK]; (void)l_spk;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float output = s->p[P_OUTPUT]; (void)output;
    float g[10];
    g[0] = sqrtf(presence * 2.0f); g[2] = sqrtf(high * 2.0f); g[4] = sqrtf(mid * 2.0f); g[6] = sqrtf(low * 2.0f); g[8] = sqrtf(sub * 2.0f);
    g[1] = (g[0] + g[2]) * 0.5f; g[3] = (g[2] + g[4]) * 0.5f; g[5] = (g[4] + g[6]) * 0.5f; g[7] = (g[6] + g[8]) * 0.5f; g[9] = g[8];
    const float hF = powf(h_spk, overallscale), lF = powf(l_spk, overallscale + 3.0f);
    const int lN = (int)ceilf(3.0f + (lF * 32.0f)), hN = (int)ceilf(3.0f + (hF * 32.0f));
    const float lInv = 1.0f / (3.0f + (lF * 32.0f));
    const float fr0 = 0.9f / overallscale;
    const int poles = (int)(powf(compress, 3.0f) * 20.0f);
    const float th = 1.0f - powf(compress * 0.9f, 2.0f);
    const float adj = ((speed * 180.0f) + 20.0f) * overallscale;
    if (!z.init) { z.mc[0] = z.mc[1] = 1.0f; z.ms[0] = z.ms[1] = 100.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        float& mc = z.mc[c]; float& ms = z.ms[c];
        for (int x = 0; x < poles; x++) {
          float fr = fr0, band = v; v = 0.0f;
          for (int y = 0; y < 9; y++) {
            float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
            A = (A * (1.0f - fr)) + ((band - S) * fr);
            const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            v += (tmp - band) * g[y];
            fr *= 0.618033988749894f;
          }
          v += band * g[9];
          v *= mc / th;
          const float a = fabsf(v);
          if (a > th) {
            mc *= ms;
            if (th / a < th) mc += th * a; else mc -= th / a;
            mc /= ms;
          } else {
            mc *= ms * ms; mc += (1.1f + th) - a; mc /= ms * ms;
          }
          mc = fmx(fmn(mc, 1.0f), th);
          v *= mc * mc;
          ms = fmx(fmn(((ms * (ms - 1.0f)) + fabsf(v * adj)) / ms, adj * 2.0f), adj);
        }
        v = sinf(fmn(fmx(v, -1.5707963f), 1.5707963f));
        float lo = v;
        for (int k = 0; k < lN; k++) {
          z.bA[c][k] = (z.bA[c][k] * (1.0f - lF)) + ((lo - z.bP[c][k]) * lF);
          lo = ((z.bP[c][k] + (z.bA[c][k] * lF)) * (1.0f - lF)) + (lo * lF);
          z.bP[c][k] = ((z.bP[c][k] + (z.bA[c][k] * lF)) * (1.0f - lF)) + (lo * lF);
          v -= lo * lInv;
        }
        for (int k = 0; k < hN; k++) {
          z.hA[c][k] = (z.hA[c][k] * (1.0f - hF)) + ((v - z.hP[c][k]) * hF);
          v = ((z.hP[c][k] + (z.hA[c][k] * hF)) * (1.0f - hF)) + (v * hF);
          z.hP[c][k] = ((z.hP[c][k] + (z.hA[c][k] * hF)) * (1.0f - hF)) + (v * hF);
        }
        io[c] = v * output;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
