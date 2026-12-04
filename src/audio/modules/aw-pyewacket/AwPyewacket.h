#pragma once
/* PYEWACKET (MESURES §419) — Airwindows' Pyewacket (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: an old-school compressor for high-definition transients — its gain follows the level, and
 * the louder, the more a rectified, blurred copy of the sound replaces it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPyewacket {
  enum { P_INPUT, P_RELEASE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float chase, lastrectL, lastrectR;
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
    z.chase = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float rect(float x, float& lastrect, float maxblur, float blurdry, float dry, float out) {
    if (x > 1.57079633f) x = 1.57079633f; if (x < -1.57079633f) x = -1.57079633f;
    float b = fabsf(x);
    const float t = 1.0f - cosf(b);
    b = lastrect * maxblur + t * blurdry;
    lastrect = t;
    return x > 0.0f ? x * dry + b * out : x * dry - b * out;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float release = s->p[P_RELEASE]; (void)release;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float fpOld = 0.618033988749894848f, fpNew = 1.0f - fpOld;
    const float inputGain = powf(10.0f, input / 20.0f);
    const float attack = (release + 0.5f) * 0.006f / overallscale;
    const float decay = (release + 0.01f) * 0.0004f / overallscale;
    const float outputGain = powf(10.0f, output / 20.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      l *= inputGain; r *= inputGain;
      float sense = fabsf(l); if (fabsf(r) > sense) sense = fabsf(r);
      if (z.chase < sense) z.chase += attack;
      if (z.chase > 1.0f) z.chase = 1.0f;
      if (z.chase > sense) z.chase -= decay;
      if (z.chase < 0.0f) z.chase = 0.0f;
      float o = z.chase, wet = z.chase;
      if (wet > 1.0f) wet = 1.0f;
      const float maxblur = wet * fpNew, blurdry = 1.0f - maxblur;
      if (o > fpOld) o = fpOld - (o - fpOld);
      if (o < 0.0f) o = 0.0f;
      const float dry = 1.0f - wet;
      l = rect(l, z.lastrectL, maxblur, blurdry, dry, o) * outputGain;
      r = rect(r, z.lastrectR, maxblur, blurdry, dry, o) * outputGain;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
