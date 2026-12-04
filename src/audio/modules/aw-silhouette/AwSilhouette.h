#pragma once
/* SILHOUETTE (MESURES §423) — Airwindows' Silhouette (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: replaces the sound by noise that follows its shape — a silhouette of it, eerie and grainy.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSilhouette {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float last[2], out[2]; uint32_t seed;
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
    z.seed = 0x9e3779b9u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float wet = dry_wet * dry_wet * dry_wet * dry_wet * dry_wet;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = x[c];
        z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
        const float n = ((float)(z.seed >> 8) * (1.0f / 16777216.0f) - 0.5f) * 2.0f;
        float br = fabsf(x[c]) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
        br = 1.0f - cosf(br);
        x[c] = x[c] > 0.0f ? br : -br;
        float sil = n * fabsf(x[c]) + n * fabsf(z.last[c]);
        z.last[c] = x[c];
        br = fabsf(sil) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
        br = sinf(br);
        sil = sil > 0.0f ? br : -br;
        x[c] = (sil + z.out[c]) * 0.5f;
        z.out[c] = sil;
        if (wet != 1.0f) x[c] = x[c] * wet + dry * (1.0f - wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
