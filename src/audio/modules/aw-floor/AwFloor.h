#pragma once
/* FLOOR (MESURES §426) — Airwindows' Floor (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Floor: a sub-bass « floor » — five one-pole lowpasses in a row, each one’s lows taken out, sine-saturated and
 * put back (the lowpass tighter on loud samples), then a Density-like sine drive.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFloor {
  enum { P_FLOOR, P_DRIVE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[2][5];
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
    const float floor = s->p[P_FLOOR]; (void)floor;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float setting = floor * floor;
    float iirAmount = ((setting / 4.0f) / overallscale) * 2.0f;
    if (iirAmount > 1.0f) iirAmount = 1.0f;
    const float tight = -1.0f / 3.0f;
    const float gaintrim = 1.0f + (setting / 4.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = dry;
        for (int k = 0; k < 5; k++) {
          float off = (1.0f + tight) + ((1.0f - fabsf(v)) * tight);
          if (off < 0.0f) off = 0.0f; if (off > 1.0f) off = 1.0f;
          z.iir[c][k] = (z.iir[c][k] * (1.0f - (off * iirAmount))) + (v * (off * iirAmount));
          const float lows = z.iir[c][k];
          v -= lows;
          float sat = lows < 0.0f ? -sinf(-lows * 1.5707963267949f) : (lows > 0.0f ? sinf(lows * 1.5707963267949f) : lows);
          v += sat;
          v *= gaintrim;
        }
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        float br = sinf(fabsf(v) * 1.57079633f) * 1.57079633f;
        br = sinf((fabsf(v) * (1.0f - drive)) + (br * drive));
        v = v > 0.0f ? (v * (1.0f - drive)) + (br * drive) : (v * (1.0f - drive)) - (br * drive);
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
