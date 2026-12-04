#pragma once
/* SOFTGATE (MESURES §419) — Airwindows' SoftGate (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a gate that mutes hiss and smooths sample tails — under the threshold the sound is slewed
 * toward its last value as the gate closes, and « Silence » sets the floor it closes to.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSoftGate {
  enum { P_THRESH, P_DARKEN, P_SILENCE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float storedL[2], storedR[2]; float gate;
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
    z.gate = 1.1f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float darken = s->p[P_DARKEN]; (void)darken;
    const float silence = s->p[P_SILENCE]; (void)silence;
    const float threshold = powf(thresh, 6.0f);
    float recovery = powf(darken * 0.5f, 6.0f) / overallscale;
    const float baseline = powf(silence, 6.0f);
    const float invrec = 1.0f - recovery;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.storedL[1] = z.storedL[0]; z.storedL[0] = l; const float diffL = z.storedL[0] - z.storedL[1];
      z.storedR[1] = z.storedR[0]; z.storedR[0] = r; const float diffR = z.storedR[0] - z.storedR[1];
      if (z.gate > 0.0f) z.gate = (z.gate - baseline) * invrec + baseline;
      if (fabsf(diffR) > threshold || fabsf(diffL) > threshold) z.gate = 1.1f;
      else {
        z.gate *= invrec;
        if (threshold > 0.0f) { z.gate += fabsf(l) / threshold * recovery; z.gate += fabsf(r) / threshold * recovery; }
      }
      if (z.gate < 0.0f) z.gate = 0.0f;
      if (z.gate < 1.0f) {
        z.storedL[0] = z.storedL[1] + diffL * z.gate;
        z.storedR[0] = z.storedR[1] + diffR * z.gate;
        l = l * z.gate + z.storedL[0] * (1.0f - z.gate);
        r = r * z.gate + z.storedR[0] * (1.0f - z.gate);
      }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
