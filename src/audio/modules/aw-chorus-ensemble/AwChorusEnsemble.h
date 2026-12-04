#pragma once
/* CHORUSENSEMBLE (MESURES §426) — Airwindows' ChorusEnsemble (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ChorusEnsemble: four taps at one, two, three and four times « Plage », swept by one sine at four phases, an « air »
 * brightener before; « Mélange » also sets how much the taps sweep. 128 KB of PSRAM.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChorusEnsemble {
  enum { P_SPEED, P_RANGE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][16386]; float sw; int gc; float ap[2], ae[2], ao[2]; bool flip, init;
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
  static inline float airBright(float v, float& prev, float& even, float& odd, bool flip) {
    float af = prev - v;
    if (flip) { even += af; odd -= af; af = even; } else { odd += af; even -= af; af = odd; }
    odd = (odd - ((odd - even) / 256.0f)) / 1.0001f;
    even = (even - ((even - odd) / 256.0f)) / 1.0001f;
    prev = v;
    return af;
  }
  static inline float tapRead(const float* p, int k, float fl) {
    return (p[k] * (1.0f - fl)) + p[k + 1] + (p[k + 2] * fl) - (((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float range = s->p[P_RANGE]; (void)range;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float spd = powf(speed, 3.0f) * 0.001f * overallscale;
    const int lim = (int)(16386 * 0.499f);
    const float rg = powf(range, 3.0f) * lim * 0.12f;
    const float mod = rg * dry_wet;
    if (!z.init) { z.sw = 1.5707963f; z.flip = true; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) io[c] += airBright(io[c], z.ap[c], z.ae[c], z.ao[c], z.flip) * dry_wet;
      z.flip = !z.flip;
      if (z.gc < 1 || z.gc > lim) z.gc = lim;
      for (int c = 0; c < 2; c++) z.d[c][z.gc + lim] = z.d[c][z.gc] = io[c];
      z.gc--;
      float acc[2] = {0.0f, 0.0f};
      for (int k = 0; k < 4; k++) {
        float off = (rg * (k + 1)) + (mod * sinf(z.sw + (float)k)); if (off < 0.0f) off = 0.0f;
        const int at = z.gc + (int)floorf(off); const float fl = off - floorf(off);
        for (int c = 0; c < 2; c++) acc[c] += tapRead(z.d[c], at, fl);
      }
      z.sw += spd; if (z.sw > 6.2831853f) z.sw -= 6.2831853f;
      for (int c = 0; c < 2; c++) { acc[c] *= 0.125f; }
      l = dry_wet != 1.0f ? (acc[0] * dry_wet) + (l * (1.0f - dry_wet)) : acc[0];
      r = dry_wet != 1.0f ? (acc[1] * dry_wet) + (r * (1.0f - dry_wet)) : acc[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
