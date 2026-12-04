#pragma once
/* GATELOPE (MESURES §420) — Airwindows' Gatelope (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a gate that closes through filters — when the sound falls under the threshold the treble
 * and the bass decay at their own speeds (a band that narrows to nothing), and an attack that opens slowly.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGatelope {
  enum { P_THRESH, P_TREB_SUS, P_BASS_SUS, P_ATTACK, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lpL[2], lpR[2], hpL[2], hpR[2]; float treble, bass; bool flip;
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
    z.treble = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float treb_sus = s->p[P_TREB_SUS]; (void)treb_sus;
    const float bass_sus = s->p[P_BASS_SUS]; (void)bass_sus;
    const float attack = s->p[P_ATTACK]; (void)attack;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float threshold = thresh * thresh;
    float trebledecay = (1.0f - treb_sus) * (1.0f - treb_sus) / 4196.0f / overallscale + 1.0f;
    float bassdecay = (1.0f - bass_sus) * (1.0f - bass_sus) / 8192.0f / overallscale + 1.0f;
    const float slowAttack = (attack * attack * attack * 3.0f + 0.003f) / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      const float hi = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
      float attackSpeed = slowAttack - hi * slowAttack * 0.5f;
      if (attackSpeed < 0.0f) attackSpeed = 0.0f;
      const int k = z.flip ? 0 : 1;                      // upstream's two filter sets, A and B, taking turns
      if (hi > threshold) {
        z.treble += attackSpeed; if (z.treble > 2.0f) z.treble = 2.0f;
        z.bass -= attackSpeed * 2.0f; if (z.bass < 0.0f) z.bass = 0.0f;
        z.lpL[k] = l; z.hpL[k] = 0.0f; z.lpR[k] = r; z.hpR[k] = 0.0f;
      } else {
        z.treble -= z.bass; z.treble /= trebledecay; z.treble += z.bass;
        z.bass -= z.treble; z.bass /= bassdecay; z.bass += z.treble;
      }
      if (z.treble >= 1.0f) { z.lpL[k] = l; z.lpR[k] = r; }
      else { z.lpL[k] = z.lpL[k] * (1.0f - z.treble) + l * z.treble; z.lpR[k] = z.lpR[k] * (1.0f - z.treble) + r * z.treble; }
      if (z.bass > 1.0f) z.bass = 1.0f;
      if (z.bass > 0.0f) { z.hpL[k] = z.hpL[k] * (1.0f - z.bass) + l * z.bass; z.hpR[k] = z.hpR[k] * (1.0f - z.bass) + r * z.bass; }
      else { z.hpL[k] = 0.0f; z.hpR[k] = 0.0f; }
      if (z.treble > z.bass) { l = z.lpL[k] - z.hpL[k]; r = z.lpR[k] - z.hpR[k]; }
      else { l = 0.0f; r = 0.0f; }
      l = (1.0f - dry_wet) * dryL + dry_wet * l;
      r = (1.0f - dry_wet) * dryR + dry_wet * r;
      z.flip = !z.flip;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
