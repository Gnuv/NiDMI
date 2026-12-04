#pragma once
/* PEAKSONLY (MESURES §426) — Airwindows' PeaksOnly (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PeaksOnly: four allpasses (149, 179, 191 and 223 samples at 44.1 kHz, primes) each behind an arcsine — the
 * transients smeared, only the peaks left standing. No control. A Mélange added (upstream has none).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPeaksOnly {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ap[4][2][512]; int x[4];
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
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static constexpr float LEN[4] = {149.0f, 179.0f, 191.0f, 223.0f};
    int m[4];
    for (int i = 0; i < 4; i++) { m[i] = (int)(LEN[i] * overallscale); if (m[i] > 511) m[i] = 511; if (m[i] < 1) m[i] = 1; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int st = 0; st < 4; st++) {
        int prev = z.x[st] - 1; if (prev < 0 || prev > m[st]) prev = m[st];
        for (int c = 0; c < 2; c++) {
          float v = io[c]; if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; v = asinf(v);
          v -= z.ap[st][c][prev] * 0.5f;
          z.ap[st][c][z.x[st]] = v;
          io[c] = v * 0.5f;
        }
        z.x[st]--; if (z.x[st] < 0 || z.x[st] > m[st]) z.x[st] = m[st];
        for (int c = 0; c < 2; c++) io[c] += z.ap[st][c][z.x[st]];
      }
      for (int c = 0; c < 2; c++) { float v = io[c]; if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f; io[c] = asinf(v) * 0.63679f; }
      if (dry_wet < 1.0f) { io[0] = (io[0] * dry_wet) + (l * (1.0f - dry_wet)); io[1] = (io[1] * dry_wet) + (r * (1.0f - dry_wet)); }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
