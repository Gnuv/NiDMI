#pragma once
/* CHIMEYGUITAR (MESURES §426) — Airwindows' ChimeyGuitar (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ChimeyGuitar: a guitar amp and cabinet — up to twenty stages of a nine-band splitter (bands by the golden ratio),
 * the five tone controls their gains, a Bézier-smoothed compression inside each band (« Vitesse » its speed), a
 * sine, then the speaker: a low cut and a high cut of up to 35 poles. Heavy.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChimeyGuitar {
  enum { P_COMPRESS, P_PRESENCE, P_HIGH, P_MID, P_LOW, P_SUB, P_H_SPK, P_L_SPK, P_SPEED, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float aS[2][20][9], aA[2][20][9]; float bP[2][36], bA[2][36], hP[2][36], hA[2][36]; float bz[2][4][9], cy[2][9]; float rA, rB; bool init;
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
    const int poles = (int)(compress * compress * 20.0f);
    z.rA = z.rB; z.rB = ((powf(speed, 4.0f) * 0.5f) + 0.0002f) / overallscale; if (z.rB > 1.0f) z.rB = 1.0f;
    if (!z.init) { z.rA = z.rB; for (int c = 0; c < 2; c++) for (int y = 0; y < 9; y++) z.cy[c][y] = 1.0f; z.init = true; }
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float t = (float)n-- / frames;
      const float rez = (z.rA * t) + (z.rB * (1.0f - t));
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c], cba = 0.0f;
        for (int x = 0; x < poles; x++) {
          float fr = fr0, band = v; v = 0.0f;
          for (int y = 0; y < 9; y++) {
            float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
            A = (A * (1.0f - fr)) + ((band - S) * fr);
            const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            v += (tmp - band) * g[y];
            fr *= 0.618033988749894f;
            float* b = z.bz[c][y]; float& cy = z.cy[c][y];   // b: A, B, C, the sum
            cy += rez; b[3] += fabsf(v) * rez;
            if (cy > 1.0f) { cy -= 1.0f; b[2] = b[1]; b[1] = b[0]; b[0] = b[3]; b[3] = 0.0f; }
            const float CB = (b[2] * (1.0f - cy)) + (b[1] * cy), BA = (b[1] * (1.0f - cy)) + (b[0] * cy);
            cba += (b[1] + (CB * (1.0f - cy)) + (BA * cy)) * 0.5f;
            v *= 1.0f - fmn(cba * 0.01f, 1.0f);
          }
          v += band * g[9];
        }
        v = sinf(v);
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
