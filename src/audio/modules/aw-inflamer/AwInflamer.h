#pragma once
/* INFLAMER (MESURES §426) — Airwindows' Inflamer (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Inflamer: a harmonic exciter — a second-harmonic curve and a softer odd one blended by « Courbe », in power-of-two
 * steps as the original, after an input trim in the same steps (« Drive »).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwInflamer {
  enum { P_DRIVE, P_CURVE, P_EFFECT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;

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
  static inline float bitGain(int b) { if (b < -2) b = -2; if (b > 17) b = 17; return b == 17 ? 0.0f : exp2f((float)-b); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float curve = s->p[P_CURVE]; (void)curve;
    const float effect = s->p[P_EFFECT]; (void)effect;
    const float gc = (drive * 0.5f) + 0.05f;
    const float gain = bitGain((int)floorf(1.0f / gc) - 2);
    const float pc = (curve * 2.0f) - 1.0f, att = 1.0f - fabsf(pc);
    const int pb = att > 0.0f ? (int)floorf(1.0f / att) : 20;
    int bl = 1, br = 1;
    if (pc > 0.25f) bl += pb;
    if (pc < -0.25f) br += pb;
    const float nega = bitGain(bl), posi = bitGain(br);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c];
        const float x = d * gain, x2 = x * x;
        const float plus = (x * 2.0f) - x2;
        const float minus = x + (x2 * x * 0.25f) - ((x2 + (x2 * x2)) * 0.0625f);
        io[c] = (((plus * posi) + (minus * nega)) * effect) + (d * (1.0f - effect));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
