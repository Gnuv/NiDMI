#pragma once
/* GOLEM (MESURES §426) — Airwindows' Golem (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Golem: two microphones of one source aligned by hand — a balance, a fine delay of one side (up to
 * 700 samples), polarity options, summed to mono.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGolem {
  enum { P_BALANCE, P_OFFSET, P_PHASE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf[4099]; int cnt;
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
    const float balance = s->p[P_BALANCE]; (void)balance;
    const float offset = s->p[P_OFFSET]; (void)offset;
    const float phase = s->p[P_PHASE]; (void)phase;
    const int ph = (int)lrintf(phase) + 1;
    const float bal = ((balance * 2.0f) - 1.0f) / 2.0f;
    float gL = 0.5f - bal, gR = 0.5f + bal;
    float range = 30.0f; if (ph == 3 || ph == 4) range = 700.0f;
    float off = powf((offset * 2.0f) - 1.0f, 5.0f) * range;
    if (ph > 4) off = 0.0f;
    if (ph > 5) { gL = 0.5f; gR = 0.5f; }
    const int nr = (int)floorf(fabsf(off)); const float farL = fabsf(off) - nr; const int fr = nr + 1; const float nearL = 1.0f - farL;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (ph == 2 || ph == 4) l = -l;
      l *= gL; r *= gR;
      if (z.cnt < 1 || z.cnt > 2048) z.cnt = 2048;
      if (off > 0.0f) { z.buf[z.cnt + 2048] = z.buf[z.cnt] = l; l = z.buf[z.cnt + nr] * nearL + z.buf[z.cnt + fr] * farL; }
      if (off < 0.0f) { z.buf[z.cnt + 2048] = z.buf[z.cnt] = r; r = z.buf[z.cnt + nr] * nearL + z.buf[z.cnt + fr] * farL; }
      z.cnt -= 1;
      l = r = l + r;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
