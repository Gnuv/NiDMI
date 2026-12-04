#pragma once
/* PRESSURE6 (MESURES §424) — Airwindows' Pressure6 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a mu-compressor of the Pressure family, reduced to its core: one linked gain that rides the
 * louder side at a self-adjusting speed, then a sine clip.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPressure6 {
  enum { P_COMPRESS, P_RATIO, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float muComp, muSpd;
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
    z.muComp = 1.0f; z.muSpd = 100.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float compress = s->p[P_COMPRESS]; (void)compress;
    const float ratio = s->p[P_RATIO]; (void)ratio;
    const float t = compress * 0.9f;
    const float threshold = 1.0f - t * t * t;
    const float adjSpd = (compress * 92.0f + 92.0f) * overallscale;
    const float wet = ratio * 0.9f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dryL = l, dryR = r;
      float in = fabsf(l); if (fabsf(r) > in) in = fabsf(r);
      in *= z.muComp / threshold; l *= z.muComp / threshold; r *= z.muComp / threshold;
      if (in > threshold) {
        z.muComp *= z.muSpd;
        if (threshold / in < threshold) z.muComp += threshold * in; else z.muComp -= threshold / in;
        z.muComp /= z.muSpd;
      } else {
        z.muComp *= z.muSpd * z.muSpd;
        z.muComp += (1.1f + threshold) - in;
        z.muComp /= z.muSpd * z.muSpd;
      }
      if (z.muComp > 1.0f) z.muComp = 1.0f; if (z.muComp < threshold) z.muComp = threshold;
      const float m2 = z.muComp * z.muComp;
      in *= m2; l *= m2; r *= m2;
      float sp = ((z.muSpd * (z.muSpd - 1.0f)) + fabsf(in * adjSpd)) / z.muSpd;
      if (sp > adjSpd * 2.0f) sp = adjSpd * 2.0f; if (sp < adjSpd) sp = adjSpd;
      z.muSpd = sp;
      float a = l * wet; a = a > 1.57079633f ? 1.57079633f : (a < -1.57079633f ? -1.57079633f : a);
      float b = r * wet; b = b > 1.57079633f ? 1.57079633f : (b < -1.57079633f ? -1.57079633f : b);
      l = dryL * (1.0f - wet * 1.1f) + sinf(a) * wet;
      r = dryR * (1.0f - wet * 1.1f) + sinf(b) * wet;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
