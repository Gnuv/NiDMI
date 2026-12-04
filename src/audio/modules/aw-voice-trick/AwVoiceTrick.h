#pragma once
/* VOICETRICK (MESURES §426) — Airwindows' VoiceTrick (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: VoiceTrick: the trick of an old voice-cancelling box — the stereo folded to mono, darkened by a
 * rotating set of one-pole lowpasses, out of phase between the sides.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwVoiceTrick {
  enum { P_TONE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float iir[6]; int cnt; float amount, last;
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
    z.amount = 1.0f; z.last = 1000.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float tone = s->p[P_TONE]; (void)tone;
    const float chase = tone * tone;
    const float speed = 300.0f / (fabsf(z.last - chase) + 1.0f);
    z.last = chase;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.amount = ((z.amount * speed) + chase) / (speed + 1.0f);
      const float a = z.amount, inv = 1.0f - a;
      float x = (l + r) * 0.5f;
      z.cnt++; if (z.cnt > 5) z.cnt = 0;
      static const uint8_t order[6][3] = {{0,1,3},{0,2,4},{0,1,5},{0,2,3},{0,1,4},{0,2,5}};
      for (int k = 0; k < 3; k++) { float& v = z.iir[order[z.cnt][k]]; v = (v * inv) + (x * a); x = v; }
      l = -x; r = x;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
