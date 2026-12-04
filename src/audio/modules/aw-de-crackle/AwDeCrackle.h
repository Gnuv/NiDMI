#pragma once
/* DECRACKLE (MESURES §426) — Airwindows' DeCrackle (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DeCrackle: a vinyl declicker — a click is a peak above the rectified program (« Seuil »), seen in a window
 * (« Fenêtre », the delay of the effect) and replaced by a six-pole lowpassed copy (« Filtre »); « Surface »
 * also smooths the quiet surface noise. At Mélange 0, the clicks alone. A window under two samples is held at one
 * (the original indexed before its buffers there).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeCrackle {
  enum { P_FILTER, P_WINDOW, P_THRESHOLD, P_SURFACE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float aA[2][1605], aB[2][1605], aC[1605]; int cnt; float iS[2][6], iAn[2][6], iC[6]; float tg[2], ck[2], prev[2], po[2];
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
  static inline int wrapIdx(int i, int n) { return i % n; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float filter = s->p[P_FILTER]; (void)filter;
    const float window = s->p[P_WINDOW]; (void)window;
    const float threshold = s->p[P_THRESHOLD]; (void)threshold;
    const float surface = s->p[P_SURFACE]; (void)surface;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const int offset = (int)(overallscale * 1.1f);
    const float maxH = overallscale;
    const float fOut = powf((filter * 0.618f) + 0.1f, 2.0f) / overallscale;
    const float fRef = powf(((1.0f - window) * 0.618f) + 0.1f, 2.0f) / overallscale;
    const float iirCut = (powf(1.0f - window, 2.0f) * 0.2f) / overallscale;
    int adj = (int)(window * (200.0f * overallscale)) - 2;
    if (adj > 1599) adj = 1599; if (adj < 1) adj = 1;
    const int len = adj + 1;
    const int halfTrig = (int)(fmn(0.5f + powf(window, 3.0f), 0.999f) * adj);
    const int halfRaw = adj / 2;
    const float th = powf(threshold * 0.618f, 2.0f) - 0.1f;
    const float surf = (1.0f - powf(1.0f - surface, 3.0f)) * 0.9f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float d[2] = {l, r};
      float bez[2];
      for (int c = 0; c < 2; c++) {
        z.prev[c] = d[c];
        float b = d[c];
        for (int x = 0; x < 6; x++) {
          z.iAn[c][x] = (z.iAn[c][x] * (1.0f - fOut)) + ((b - z.iS[c][x]) * fOut);
          b = ((z.iS[c][x] + (z.iAn[c][x] * fOut)) * (1.0f - fOut)) + (b * fOut);
          z.iS[c][x] = ((z.iS[c][x] + (z.iAn[c][x] * fOut)) * (1.0f - fOut)) + (b * fOut);
        }
        bez[c] = b;
      }
      float rect = fabsf(l * r * 64.0f);
      for (int x = 0; x < 6; x++) {
        rect = fabsf((z.iC[x] * (1.0f - fRef)) + (rect * fRef));
        z.iC[x] = (z.iC[x] * (1.0f - fRef)) + (rect * fRef);
      }
      if (z.cnt < 0 || z.cnt > adj) z.cnt = 0;
      z.aA[0][z.cnt] = l; z.aA[1][z.cnt] = r; z.aB[0][z.cnt] = bez[0]; z.aB[1][z.cnt] = bez[1]; z.aC[z.cnt] = rect;
      z.cnt++; if (z.cnt > adj) z.cnt = 0;
      const float nearV = rect, farV = z.aC[z.cnt];
      float pv[2], ov[2], ob[2], tr[2], dc[2];
      for (int c = 0; c < 2; c++) {
        pv[c] = z.aA[c][wrapIdx(z.cnt + halfRaw + offset, len)];
        ov[c] = z.aA[c][wrapIdx(z.cnt + halfRaw, len)];
        ob[c] = z.aB[c][wrapIdx(z.cnt + halfRaw, len)];
        tr[c] = z.aA[c][wrapIdx(z.cnt + halfTrig, len)];
        dc[c] = powf(fmx((fabsf(tr[c]) - th) - fmx(nearV, farV), 0.0f) * 16.0f, 3.0f);
        z.tg[c] = fmx(z.tg[c] - iirCut, 0.0f);
      }
      for (int c = 0; c < 2; c++) {
        if (dc[c] > z.tg[c]) z.tg[c] = fmn(dc[c], maxH);
        if (dc[1 - c] * 0.618f > z.tg[c]) z.tg[c] = fmn(dc[1 - c] * 0.618f, maxH);
      }
      const float recVol = fmx(fmx(nearV, farV), fmx(pv[0], pv[1])) + 0.001f;
      const float gate = fmx(surf - (recVol * surf * 4.0f), 0.0f);
      float io[2];
      for (int c = 0; c < 2; c++) {
        z.ck[c] = fmn(z.ck[c] + iirCut, z.tg[c]);
        const float k = fmn(z.ck[c], 1.0f);
        float v = (ob[c] * k) + (ov[c] * (1.0f - k));
        if (dry_wet < 1.0f && dry_wet > 0.0f) v = (v * dry_wet) + (ov[c] * (1.0f - dry_wet));
        if (dry_wet == 0.0f) v = ov[c] - v;
        const float sf = sinf(fmn((fabsf(ov[c] - pv[c]) / recVol) * surf, 3.14159265f)) * 0.5f;
        if (surf > 0.0f && dry_wet > 0.0f) {
          v = (z.po[c] * sf) + (v * (1.0f - sf));
          v = (z.po[c] * gate) + (v * (1.0f - gate));
          z.po[c] = (z.po[c] * gate) + (v * (1.0f - gate));
        }
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
