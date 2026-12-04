#pragma once
/* POP3 (MESURES §420) — Airwindows' Pop3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the dynamics of ConsoleX — a compressor (threshold, ratio, attack, release) and a gate
 * whose sustain holds it open, then closes it along a quarter sine.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPop3 {
  enum { P_C_THRESH, P_C_RATIO, P_C_ATTACK, P_C_RELEASE, P_G_THRESH, P_G_RATIO, P_G_SUSTAIN, P_G_RELEASE, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float compL, compR, gate;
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
    z.compL = z.compR = z.gate = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float c_thresh = s->p[P_C_THRESH]; (void)c_thresh;
    const float c_ratio = s->p[P_C_RATIO]; (void)c_ratio;
    const float c_attack = s->p[P_C_ATTACK]; (void)c_attack;
    const float c_release = s->p[P_C_RELEASE]; (void)c_release;
    const float g_thresh = s->p[P_G_THRESH]; (void)g_thresh;
    const float g_ratio = s->p[P_G_RATIO]; (void)g_ratio;
    const float g_sustain = s->p[P_G_SUSTAIN]; (void)g_sustain;
    const float g_release = s->p[P_G_RELEASE]; (void)g_release;
    const float compThresh = powf(c_thresh, 4.0f);
    const float compRatio = 1.0f - (1.0f - c_ratio) * (1.0f - c_ratio);
    const float compAttack = 1.0f / ((c_attack * c_attack * c_attack * 5000.0f + 500.0f) * overallscale);
    const float compRelease = 1.0f / ((powf(c_release, 5.0f) * 50000.0f + 500.0f) * overallscale);
    const float gateThresh = powf(g_thresh, 4.0f);
    const float gateRatio = 1.0f - (1.0f - g_ratio) * (1.0f - g_ratio);
    const float gateSustain = 1.57079633f * powf(g_sustain + 1.0f, 4.0f);
    const float gateRelease = 1.0f / ((powf(g_release, 5.0f) * 500000.0f + 500.0f) * overallscale);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (fabsf(l) > compThresh) { z.compL -= z.compL * compAttack; z.compL += compThresh / fabsf(l) * compAttack; }
      else z.compL = z.compL * (1.0f - compRelease) + compRelease;
      if (fabsf(r) > compThresh) { z.compR -= z.compR * compAttack; z.compR += compThresh / fabsf(r) * compAttack; }
      else z.compR = z.compR * (1.0f - compRelease) + compRelease;
      if (z.compL > z.compR) z.compL -= z.compL * compAttack;
      if (z.compR > z.compL) z.compR -= z.compR * compAttack;
      if (fabsf(l) > gateThresh || fabsf(r) > gateThresh) z.gate = gateSustain;
      else z.gate *= 1.0f - gateRelease;
      if (z.gate < 0.0f) z.gate = 0.0f;
      z.compL = z.compL > 1.0f ? 1.0f : (z.compL < 0.0f ? 0.0f : z.compL);
      z.compR = z.compR > 1.0f ? 1.0f : (z.compR < 0.0f ? 0.0f : z.compR);
      l *= (1.0f - compRatio) + z.compL * compRatio;
      r *= (1.0f - compRatio) + z.compR * compRatio;
      if (z.gate < 1.57079633f) {
        const float g = (1.0f - gateRatio) + sinf(z.gate) * gateRatio;
        l *= g; r *= g;
      }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
