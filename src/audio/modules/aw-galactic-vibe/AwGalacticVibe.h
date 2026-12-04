#pragma once
/* GALACTICVIBE (MESURES §426) — Airwindows' GalacticVibe (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: GalacticVibe: the vibrato of Galactic — a short delay swept by a sine, the two sides a quarter turn
 * apart, its speed drifting at random.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGalacticVibe {
  enum { P_DRIFT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float aL[258], aR[258]; float vib, oldfpd; int cnt; uint32_t seed;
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
    z.vib = 3.0f; z.oldfpd = 429496.7295f; z.cnt = 1; z.seed = 2463534242u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drift = s->p[P_DRIFT]; (void)drift;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float dr = drift * drift * drift * 0.001f;
    const int dM = 256;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float d0 = l, d1 = r;
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      z.vib += z.oldfpd * dr;
      if (z.vib > 6.283185307f) { z.vib = 0.0f; z.oldfpd = 0.4294967295f + ((float)z.seed * 0.0000000000618f); }
      z.aL[z.cnt] = l; z.aR[z.cnt] = r;
      z.cnt++; if (z.cnt < 0 || z.cnt > dM) z.cnt = 0;
      const float oL = (sinf(z.vib) + 1.0f) * 127.0f, oR = (sinf(z.vib + 1.570796327f) + 1.0f) * 127.0f;
      const int wL = z.cnt + (int)oL, wR = z.cnt + (int)oR;
      const float fL = oL - floorf(oL), fR = oR - floorf(oR);
      l = z.aL[wL - (wL > dM ? dM + 1 : 0)] * (1.0f - fL) + z.aL[wL + 1 - (wL + 1 > dM ? dM + 1 : 0)] * fL;
      r = z.aR[wR - (wR > dM ? dM + 1 : 0)] * (1.0f - fR) + z.aR[wR + 1 - (wR + 1 > dM ? dM + 1 : 0)] * fR;
      if (dry_wet != 1.0f) { l = (l * dry_wet) + (d0 * (1.0f - dry_wet)); r = (r * dry_wet) + (d1 * (1.0f - dry_wet)); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
