#pragma once
/* VIBRATO (MESURES §426) — Airwindows' Vibrato (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Vibrato: a vibrato whose sweep is itself frequency-modulated (through zero), an « air » treble
 * restored before it, Inv/Wet after.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwVibrato {
  enum { P_SPEED, P_DEPTH, P_FM_SPEED, P_FM_DEPTH, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[2][16386]; float sweep, sweepB; int gcount; float aPrev[2], aEven[2], aOdd[2]; bool flip;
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
    z.sweep = z.sweepB = 1.570796327f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float fm_speed = s->p[P_FM_SPEED]; (void)fm_speed;
    const float fm_depth = s->p[P_FM_DEPTH]; (void)fm_depth;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    const float sp = powf(0.1f + speed, 6.0f), dp = (depth * depth * depth / sqrtf(sp)) * 4.0f;
    const float spB = powf(0.1f + fm_speed, 6.0f), dpB = fm_depth * fm_depth * fm_depth / sqrtf(spB);
    const float wet = (inv_wet * 2.0f) - 1.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float f = z.aPrev[c] - io[c];
        if (z.flip) { z.aEven[c] += f; z.aOdd[c] -= f; f = z.aEven[c]; } else { z.aOdd[c] += f; z.aEven[c] -= f; f = z.aOdd[c]; }
        z.aOdd[c] = (z.aOdd[c] - ((z.aOdd[c] - z.aEven[c]) / 256.0f)) / 1.0001f;
        z.aEven[c] = (z.aEven[c] - ((z.aEven[c] - z.aOdd[c]) / 256.0f)) / 1.0001f;
        z.aPrev[c] = io[c];
        io[c] += f;
      }
      z.flip = !z.flip;
      if (z.gcount < 1 || z.gcount > 8192) z.gcount = 8192;
      const float off = dp + (dp * sinf(z.sweep));
      const int cnt = z.gcount + (int)floorf(off); const float fr = off - floorf(off);
      for (int c = 0; c < 2; c++) {
        float* p = z.buf[c];
        p[z.gcount + 8192] = p[z.gcount] = io[c];
        float x = p[cnt] * (1.0f - fr) + p[cnt + 1] + p[cnt + 2] * fr;
        x -= ((p[cnt] - p[cnt + 1]) - (p[cnt + 1] - p[cnt + 2])) / 50.0f;
        x *= 0.5f;
        io[c] = wet != 1.0f ? (x * wet) + (d[c] * (1.0f - fabsf(wet))) : x;
      }
      z.sweep += sp + (spB * sinf(z.sweepB) * dpB);
      z.sweepB += spB;
      if (z.sweep > 6.283185307f) z.sweep -= 6.283185307f;
      if (z.sweep < 0.0f) z.sweep += 6.283185307f;
      if (z.sweepB > 6.283185307f) z.sweepB -= 6.283185307f;
      z.gcount--;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
