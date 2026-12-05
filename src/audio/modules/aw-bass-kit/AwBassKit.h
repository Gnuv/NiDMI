#pragma once
/* BASSKIT (MESURES §426) — Airwindows' BassKit (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: BassKit: a bass enhancer on the mono sum — a resonant « head bump » (three cubic-limited integrators taking turns,
 * their random cross-blend the fuzz) after a 22-pole highpass, and a sub-octave made by flipping its sign at every
 * second zero crossing; both added back at their own (bipolar) levels.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBassKit {
  enum { P_DRIVE, P_VOICING, P_BASS_OUT, P_SUB_OUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float dA, dB, dC, dD, dE, dF; float hb[3], sb[3]; float hp[22]; float w, x, y, zz; float gate; bool wasNeg, subOct, init; int bflip; uint32_t seed;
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
  static inline float bump(float* b, int k, float add, float hbf, float randy, float inv, float clamp) {
    b[k] += add;
    b[k] -= b[k] * b[k] * b[k] * hbf;
    float v = inv * b[k];
    for (int i = 0; i < 3; i++) if (i != k) v += randy * b[i];
    b[k] = v;
    if (b[k] > 0.0f) b[k] -= clamp;
    if (b[k] < 0.0f) b[k] += clamp;
    return b[k];
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float voicing = s->p[P_VOICING]; (void)voicing;
    const float bass_out = s->p[P_BASS_OUT]; (void)bass_out;
    const float sub_out = s->p[P_SUB_OUT]; (void)sub_out;
    const float bassGain = drive * 0.1f;
    const float hbf = ((voicing * 0.1f) + 0.02f) / overallscale;
    const float iirAmount = hbf / 44.1f;
    float bo = (bass_out * 2.0f) - 1.0f; bo *= fabsf(bo);
    float so = (sub_out * 2.0f) - 1.0f; so *= fabsf(so) * 4.0f;
    if (!z.init) { z.gate = 1.0f; z.bflip = 1; z.seed = 0x9E3779B9u; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float a = (l + r) / 2.0f;
      z.dA = (z.dA * (1.0f - hbf)) + (a * hbf); a = z.dA;
      z.dB = (z.dB * (1.0f - hbf)) + (a * hbf); a = z.dB;
      z.gate += fabsf(a * 10.0f); z.gate -= 0.001f;
      if (z.gate > 1.0f) z.gate = 1.0f;
      if (z.gate < 0.0f) z.gate = 0.0f;
      const float clamp = (1.0f - z.gate) * 0.00001f;
      if (a > 0.0f) { if (z.wasNeg) z.subOct = !z.subOct; z.wasNeg = false; } else z.wasNeg = true;
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      float randy = ((float)z.seed / 4294967295.0f) * 0.111f;
      const float inv = 1.0f - randy; randy /= 2.0f;
      for (int i = 0; i < 22; i++) { z.hp[i] = (z.hp[i] * (1.0f - iirAmount)) + (a * iirAmount); a -= z.hp[i]; }
      const int k = (z.bflip < 1 || z.bflip > 3 ? 1 : z.bflip) - 1;
      float head = bump(z.hb, k, a * bassGain, hbf, randy, inv, clamp);
      z.w = (z.w * (1.0f - iirAmount)) + (head * iirAmount); head -= z.w;
      z.x = (z.x * (1.0f - iirAmount)) + (head * iirAmount); head -= z.x;
      float sub = head;
      z.y = (z.y * (1.0f - iirAmount)) + (sub * iirAmount); sub -= z.y;
      z.dC = (z.dC * (1.0f - hbf)) + (sub * hbf); sub = z.dC;
      z.dD = (z.dD * (1.0f - hbf)) + (sub * hbf); sub = z.dD;
      sub = fabsf(sub); if (!z.subOct) sub = -sub;
      sub = bump(z.sb, k, sub, hbf, randy, inv, clamp);
      z.zz = (z.zz * (1.0f - hbf)) + (sub * hbf); sub = z.zz;
      z.dE = (z.dE * (1.0f - iirAmount)) + (sub * iirAmount); sub = z.dE;
      z.dF = (z.dF * (1.0f - iirAmount)) + (sub * iirAmount); sub = z.dF;
      const float add = (head * bo) + (sub * so);
      l += add; r += add;
      z.bflip++; if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
