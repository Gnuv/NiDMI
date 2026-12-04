#pragma once
/* DUBPLATE (MESURES §426) — Airwindows' DubPlate (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DubPlate: what cutting a dub plate does — the side bass taken away, the mid deep bass softened,
 * two slew clamps softening the highs.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubPlate {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA, iB, iC, iD; bool flip; float sA[2], sB[2];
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
    z.flip = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float rs = 0.1f / overallscale, iSide = 0.287496f * rs, iMid = 0.20123f * rs;
    const float thA = 0.15f / overallscale, thB = 0.127f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float d0 = l, d1 = r;
      float mid = l + r, side = l - r;
      float t = side, corr;
      if (z.flip) { z.iA = (z.iA * (1.0f - iSide)) + (t * iSide); t -= z.iA; corr = z.iA; }
      else { z.iB = (z.iB * (1.0f - iSide)) + (t * iSide); t -= z.iB; corr = z.iB; }
      z.iC = (z.iC * (1.0f - iSide)) + (t * iSide); corr += z.iC * 0.162f;
      side -= sinf(corr);
      z.flip = !z.flip;
      z.iD = (z.iD * (1.0f - iMid)) + (mid * iMid);
      mid -= sinf(z.iD);
      float io[2] = {(mid + side) / 2.0f, (mid - side) / 2.0f};
      for (int c = 0; c < 2; c++) {
        float x = io[c], tmp = x;
        float s = thA * cosf(z.sA[c] * z.sA[c]);
        if (x - z.sA[c] > s) tmp = z.sA[c] + s;
        if (-(x - z.sA[c]) > s) tmp = z.sA[c] - s;
        z.sA[c] = tmp > 1.0f ? 1.0f : (tmp < -1.0f ? -1.0f : tmp);
        x = (x * 0.5f) + (z.sA[c] * 0.5f);
        s = thB * cosf(z.sB[c] * z.sB[c]);
        if (x - z.sB[c] > s) tmp = z.sB[c] + s;
        if (-(x - z.sB[c]) > s) tmp = z.sB[c] - s;
        z.sB[c] = tmp > 1.0f ? 1.0f : (tmp < -1.0f ? -1.0f : tmp);
        io[c] = (x * 0.414f) + (z.sB[c] * 0.586f);
      }
      l = (d0 * (1.0f - dry_wet)) + (io[0] * dry_wet); r = (d1 * (1.0f - dry_wet)) + (io[1] * dry_wet);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
