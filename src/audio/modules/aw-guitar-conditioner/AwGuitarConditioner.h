#pragma once
/* GUITARCONDITIONER (MESURES §424) — Airwindows' GuitarConditioner (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a guitar’s tone, conditioned: the signal split into a treble and a bass band by
 * level-dependent highpasses, each slew-limited at its own rate, then merged.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGuitarConditioner {
  enum { P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastT[2], lastB[2], iirT[2][2], iirB[2][2]; bool flip;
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
    const float iirTreble = 2.0f * 0.287496f / overallscale, iirBass = 2.0f * 0.085184f / overallscale;
    const float threshTreble = 0.0081f / overallscale, threshBass = 0.0256f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float x[2] = {l, r};
      const int k = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        float t = x[c] * 2.0f, b = x[c];
        float off = (1.0f - 0.3333333333f) + (1.0f - fabsf(t)) * -0.3333333333f;
        off = off < 0.0f ? 0.0f : (off > 1.0f ? 1.0f : off);
        z.iirT[c][k] = z.iirT[c][k] * (1.0f - off * iirTreble) + t * (off * iirTreble); t -= z.iirT[c][k];
        off = (1.0f - 0.6666666666f) + fabsf(b) * 0.6666666666f;
        off = off < 0.0f ? 0.0f : (off > 1.0f ? 1.0f : off);
        z.iirB[c][k] = z.iirB[c][k] * (1.0f - off * iirBass) + b * (off * iirBass); b -= z.iirB[c][k];
        float cl = t - z.lastT[c];
        if (cl > threshTreble) t = z.lastT[c] + threshTreble;
        if (-cl > threshTreble) t = z.lastT[c] - threshTreble;
        z.lastT[c] = t;
        cl = b - z.lastB[c];
        if (cl > threshBass) b = z.lastB[c] + threshBass;
        if (-cl > threshBass) b = z.lastB[c] - threshBass;
        z.lastB[c] = b;
        x[c] = t + b;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      if (dry_wet < 1.0f) { l = l * dry_wet + dryL * (1.0f - dry_wet); r = r * dry_wet + dryR * (1.0f - dry_wet); }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
