#pragma once
/* PURESTCONSOLE4BUSS (MESURES §425) — Airwindows' PurestConsole4Buss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the PurestConsole4 buss: the arcsine as its series (ten terms), then a fader and a pan chased
 * smoothly along a curve.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPurestConsole4Buss {
  enum { P_SMOOTH, P_PAN, P_FADER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bz[9];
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
  // PurestConsole4: the fader and the pan chased along a quadratic Bezier, a new target every « stepped » samples.
  static inline void pc4Gains(float* b, float rez, float trim, float fad, float pan) {
    b[8] += rez;
    if (b[8] > trim) {
      b[8] = 0.0f;
      b[2] = b[1]; b[1] = b[0]; b[6] = b[5]; b[5] = b[4];
      const float gain = fad * fad * 1.414213562373094f;
      b[0] = gain * sinf(1.57079633f - pan * 1.57079633f);
      b[4] = gain * sinf(pan * 1.57079633f);
    }
    const float t = b[8];
    b[3] = b[1] + (b[2] * (1.0f - t) * (1.0f - t)) + (b[1] * 2.0f * (1.0f - t) * t) + (b[0] * t * t);
    b[7] = b[5] + (b[6] * (1.0f - t) * (1.0f - t)) + (b[5] * 2.0f * (1.0f - t) * t) + (b[4] * t * t);
  }
  static inline float pc4Asin(float x) {
    x = x > 1.1f ? 1.1f : (x < -1.1f ? -1.1f : x);
    const float X = x * x; float t = x * X;
    static const float k[10] = {0.16666666666666666f, 0.075f, 0.04464285714285714f, 0.03038194444444444f, 0.02237215909090909f,
      0.01735276442307692f, 0.01396484375f, 0.01155180089613970f, 0.00976160952919407f, 0.00839033580961681f};
    for (int i = 0; i < 10; i++) { x += t * k[i]; t *= X; }
    return x;
  }
  static inline float pc4Sin(float x) {
    x = x > 1.57079633f ? 1.57079633f : (x < -1.57079633f ? -1.57079633f : x);
    const float X = x * x; float t = x * X;
    static const float k[10] = {-0.16666666666666666f, 0.00833333333333333f, -0.00019841269841269f, 0.00000275573192239f,
      -0.00000002505210838f, 0.00000000016059043f, -0.00000000000076471f, 0.00000000000000281f, -0.00000000000000000822f, 0.0f};
    for (int i = 0; i < 9; i++) { x += t * k[i]; t *= X; }
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float smooth = s->p[P_SMOOTH]; (void)smooth;
    const float pan = s->p[P_PAN]; (void)pan;
    const float fader = s->p[P_FADER]; (void)fader;
    float rez = powf((1.0f - smooth) * 0.25f, 3.0f) / overallscale; if (rez < 0.00001f) rez = 0.00001f;
    int stepped = 999999; if (rez > 0.000001f) stepped = (int)(1.0f / rez); rez = 0.99999999f / (float)stepped;
    const float bTrim = 1.0f - (rez * ((float)stepped / (stepped + 1.0f)));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l = pc4Asin(l); r = pc4Asin(r);
      pc4Gains(z.bz, rez, bTrim, fader, pan);
      l *= z.bz[3]; r *= z.bz[7];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
