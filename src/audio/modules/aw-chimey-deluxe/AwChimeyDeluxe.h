#pragma once
/* CHIMEYDELUXE (MESURES §426) — Airwindows' ChimeyDeluxe (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ChimeyDeluxe: a guitar-amp voicing — sixteen stages of a twelve-band splitter (bands spaced by 0.618), each band
 * with its gain (the ten controls, the top ones shared), each stage followed by a Bézier-smoothed level that
 * presses the signal down (the compression of a chimey clean amp). Heavy: 384 one-pole steps a sample.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChimeyDeluxe {
  enum { P_HELL, P_FIZZ, P_PICK, P_SATAN, P_DANGER, P_CRITICAL, P_H_MEAT, P_L_MEAT, P_SWING, P_RARELY, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float aS[2][16][12], aA[2][16][12]; float bz[16][13]; bool init;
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
    for (int i = 0; i < 10; i++) { g[i + 1] = (ctl[i] + 1.5f) * 0.5f; if (pad > g[i + 1]) pad = g[i + 1]; if (drive < g[i + 1]) drive = g[i + 1]; }
    g[0] = (1.0f + g[1]) * 0.5f; if (g[0] > g[1]) g[0] = g[1];
    g[12] = g[11] = g[10];
    if (drive > 1.0f) drive = powf(drive, drive * 2.0f);
    const float tune = 0.618f + (overallscale * 0.0055f);
    float bezRez = (pad * drive * 0.0005f) / overallscale;
    const int bff = (int)(1.0f / bezRez);
    float bft = (float)bff / (bff + 1.0f);
    bezRez = 1.0f / bff;
    bft = 1.0f - (bezRez * bft);
    if (!z.init) { for (int x = 0; x < 16; x++) z.bz[x][12] = 1.0f; z.init = true; }
    const float fr0 = (0.92f / overallscale) + (overallscale * 0.01f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      enum { AL, BL, CL, SL, AR, BR, CR, SR, CY = 12 };
      float io[2] = {l, r};
      for (int x = 0; x < 16; x++) {
        for (int c = 0; c < 2; c++) {
          float fr = fr0, band = io[c], acc = 0.0f;
          for (int y = 0; y < 12; y++) {
            float& A = z.aA[c][x][y]; float& S = z.aS[c][x][y];
            A = (A * (1.0f - fr)) + ((band - S) * fr);
            const float tmp = band; band = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            S = ((S + (A * fr)) * (1.0f - fr)) + (band * fr);
            acc += (tmp - band) * g[y];
            fr *= tune;
          }
          io[c] = acc + band;
        }
        float* b = z.bz[x];
        b[CY] += bezRez;
        b[SL] += fabsf(io[0]) * bezRez; b[SR] += fabsf(io[1]) * bezRez;
        if (b[CY] > 1.0f) {
          b[CY] = 0.0f;
          b[CL] = b[BL]; b[BL] = b[AL]; b[AL] = b[SL]; b[SL] = 0.0f;
          b[CR] = b[BR]; b[BR] = b[AR]; b[AR] = b[SR]; b[SR] = 0.0f;
        }
        const float zz = b[CY] * bft;
        const float CBL = (b[CL] * (1.0f - zz)) + (b[BL] * zz), BAL = (b[BL] * (1.0f - zz)) + (b[AL] * zz);
        const float CBR = (b[CR] * (1.0f - zz)) + (b[BR] * zz), BAR = (b[BR] * (1.0f - zz)) + (b[AR] * zz);
        const float cl = fmn(fmx((b[BL] + (CBL * (1.0f - zz)) + (BAL * zz)) * drive * 0.23f, 0.0f), 1.5707963f);
        const float cr = fmn(fmx((b[BR] + (CBR * (1.0f - zz)) + (BAR * zz)) * drive * 0.23f, 0.0f), 1.5707963f);
        io[0] *= 1.0f - sinf(cl); io[1] *= 1.0f - sinf(cr);
      }
      l = fmn(fmx((io[0] / drive) * pad, -1.0f), 1.0f);
      r = fmn(fmx((io[1] / drive) * pad, -1.0f), 1.0f);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
