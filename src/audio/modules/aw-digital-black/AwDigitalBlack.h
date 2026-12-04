#pragma once
/* DIGITALBLACK (MESURES §419) — Airwindows' DigitalBlack (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a quick, staccato gate — it opens by whole half-waves (counted from the last zero crossing)
 * and closes into a rectified ghost of the sound.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDigitalBlack {
  enum { P_THRESH, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    bool negL, negR; int crossL, crossR; float rollL, rollR;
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
  static inline float gateSide(float x, bool& neg, int& cross, float& roll, float threshold, float release) {
    if (x > 0.0f) { if (neg) cross = 0; neg = false; } else { cross += 1; neg = true; }
    if (cross > 6000) cross = 6000;
    if (fabsf(x) > threshold) { if (roll < (float)cross) roll = (float)cross; } else roll -= release;
    if (roll < 0.0f) roll = 0.0f;
    const float gate = roll < 1.0f ? roll : 1.0f;
    const float b = 1.0f - cosf(fabsf(x));
    x = x > 0.0f ? x * gate + b * (1.0f - gate) : x * gate - b * (1.0f - gate);
    if (gate == 0.0f && fabsf(x * 3.0f) < threshold) x = 0.0f;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float threshold = powf(thresh, 4.0f) / 3.0f + 0.00018f;
    const float release = 0.0064f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      l = gateSide(l, z.negL, z.crossL, z.rollL, threshold, release);
      r = gateSide(r, z.negR, z.crossR, z.rollR, threshold, release);
      l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet);
      out[0][i] = l; out[1][i] = r;
    }
  }
};
