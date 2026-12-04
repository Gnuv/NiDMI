#pragma once
/* ENSEMBLE (MESURES §426) — Airwindows' Ensemble (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Ensemble: up to 48 voices of a chorus, each a tap swept by its own slow sine (spread over half a turn, each a little
 * slower), « Plénitude » the speed and depth; an « air » brightener before. Its delay line is 2 048 samples (the
 * original kept 32 767; the deepest tap reaches ~950 at 44.1 kHz).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwEnsemble {
  enum { P_VOICES, P_FULLNESS, P_BRIGHTEN, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][4100]; float sw[49]; int gc; float ap[2], ae[2], ao[2]; bool flip, init;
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
    const float voices = s->p[P_VOICES]; (void)voices;
    const float fullness = s->p[P_FULLNESS]; (void)fullness;
    const float brighten = s->p[P_BRIGHTEN]; (void)brighten;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float spd = powf(0.4f + (fullness / 12.0f), 10.0f) * overallscale;
    const float depth = 0.002f / spd;
    int taps = (int)lrintf(voices); if (taps < 2) taps = 2; if (taps > 48) taps = 48;
    const float hapi = 3.14159265f / taps, tupi = 6.2831853f;
    float st[49], so[49], sp[49];
    for (int c = 1; c <= taps; c++) { st[c] = depth * c; so[c] = hapi * (c - 1); sp[c] = spd / (1.0f + ((float)c / taps)); }
    if (!z.init) { for (int c = 0; c < 49; c++) z.sw[c] = 1.5707963f; z.flip = true; z.init = true; }
    const float norm = 1.0f / (4.0f * sqrtf((float)taps));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r}, tmp[2];
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        float af = z.ap[c] - v;
        if (z.flip) { z.ae[c] += af; z.ao[c] -= af; af = z.ae[c]; }
        else { z.ao[c] += af; z.ae[c] -= af; af = z.ao[c]; }
        z.ao[c] = (z.ao[c] - ((z.ao[c] - z.ae[c]) / 256.0f)) / 1.0001f;
        z.ae[c] = (z.ae[c] - ((z.ae[c] - z.ao[c]) / 256.0f)) / 1.0001f;
        z.ap[c] = v;
        io[c] = v + (af * brighten);
      }
      z.flip = !z.flip;
      if (z.gc < 1 || z.gc > 2048) z.gc = 2048;
      for (int c = 0; c < 2; c++) { z.d[c][z.gc + 2048] = z.d[c][z.gc] = io[c]; tmp[c] = io[c]; }
      for (int e = 1; e <= taps; e++) {
        float off = st[e] + (depth * sinf(z.sw[e] + so[e]));
        if (off > 2045.0f) off = 2045.0f; if (off < 0.0f) off = 0.0f;
        const float fl = off - floorf(off);
        const int k = z.gc + (int)floorf(off);
        for (int c = 0; c < 2; c++) {
          const float* p = z.d[c];
          tmp[c] += (p[k] * (1.0f - fl)) + p[k + 1] + (p[k + 2] * fl);
          tmp[c] -= ((p[k] - p[k + 1]) - (p[k + 1] - p[k + 2])) / 50.0f;
        }
        z.sw[e] += sp[e]; if (z.sw[e] > tupi) z.sw[e] -= tupi;
      }
      z.gc--;
      l = dry_wet != 1.0f ? (tmp[0] * norm * dry_wet) + (l * (1.0f - dry_wet)) : tmp[0] * norm;
      r = dry_wet != 1.0f ? (tmp[1] * norm * dry_wet) + (r * (1.0f - dry_wet)) : tmp[1] * norm;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
