#pragma once
/* CHANNEL8 (MESURES §425) — Airwindows' Channel8 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a console channel: a highpass whose cutoff bends with the level, Console7’s saturation and a
 * fat sine past its middle, Slew3’s clamp — a Neve, an API or an SSL.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChannel8 {
  enum { P_CONSOLE, P_DRIVE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iA[2], iB[2], a[2], b[2], cc[2]; bool flip;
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
    const float console = s->p[P_CONSOLE]; (void)console;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float output = s->p[P_OUTPUT]; (void)output;
    const int ct = (int)console;
    const float iirAmount = ct == 1 ? 0.004096f : (ct == 2 ? 0.004913f : 0.005832f);
    const float threshold = ct == 1 ? 0.59969536f : (ct == 2 ? 0.84934656f : 0.33362176f);
    const float liir = iirAmount / overallscale;
    float density = drive * 2.0f, phattity = density - 1.0f;
    if (density > 1.0f) density = 1.0f; if (phattity < 0.0f) phattity = 0.0f;
    const float nonLin = 5.0f - density;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float diel = fabsf(2.0f - ((x[c] + nonLin) / nonLin));
        float& i = z.flip ? z.iA[c] : z.iB[c];
        i = (i * (1.0f - (liir * diel))) + (x[c] * liir * diel);
        x[c] -= i;
        x[c] = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
        const float phat = sinf(x[c] * 1.57079633f);
        x[c] *= 1.2533141373155f;
        const float a = fabsf(x[c]);
        const float dist = sinf(x[c] * a) / (a == 0.0f ? 1.0f : a);
        x[c] = dist;
        if (density < 1.0f) x[c] = (d[c] * (1.0f - density)) + (dist * density);
        if (phattity > 0.0f) x[c] = (x[c] * (1.0f - phattity)) + (phat * phattity);
        float clamp = (z.b[c] - z.cc[c]) * 0.381966011250105f;
        clamp -= (z.a[c] - z.b[c]) * 0.6180339887498948482045f;
        clamp += x[c] - z.a[c];
        z.cc[c] = z.b[c]; z.b[c] = z.a[c]; z.a[c] = x[c];
        if (clamp > threshold) x[c] = z.b[c] + threshold;
        if (-clamp > threshold) x[c] = z.b[c] - threshold;
        z.a[c] = (z.a[c] * 0.381966011250105f) + (x[c] * 0.6180339887498948482045f);
        if (output < 1.0f) x[c] *= output;
      }
      z.flip = !z.flip;
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
