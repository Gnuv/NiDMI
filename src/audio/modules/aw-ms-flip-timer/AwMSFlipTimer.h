#pragma once
/* MSFLIPTIMER (MESURES §423) — Airwindows' MSFlipTimer (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: goes from stereo to mono and back every few minutes, with a 0.1 s crossfade — to check a mix
 * both ways.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwMSFlipTimer {
  enum { P_MINUTES, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    uint32_t tick;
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
    const float minutes = s->p[P_MINUTES]; (void)minutes;
    const uint32_t time = (uint32_t)(minutes * 60.0f * (float)s->rate);
    const uint32_t transition = (uint32_t)((float)s->rate * 0.1f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float il = l, ir = r, mono = (l + r) * 0.5f;
      z.tick++;
      if (z.tick > time * 2) z.tick = 0;
      const bool toMono = z.tick >= time;
      const uint32_t t = toMono ? z.tick - time : z.tick;
      if (t < transition) {
        float cf = (float)t / (float)transition;
        // first half: from mono to stereo; second: from stereo to mono
        float wS = cf < 0.5f ? cf : 1.0f - fabsf(cf - 1.0f);
        if (toMono) wS = 1.0f - wS;
        l = il * wS + mono * (1.0f - wS); r = ir * wS + mono * (1.0f - wS);
      } else if (toMono) { l = r = mono; }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
