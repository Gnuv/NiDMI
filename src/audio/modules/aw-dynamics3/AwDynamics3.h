#pragma once
/* DYNAMICS3 (MESURES §424) — Airwindows' Dynamics3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the Bézier compressor of ConsoleX alone: a linked gain smoothed by an undersampled Bézier
 * curve, and a Taylor-series sine after it — compression to one side, expansion to the other.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDynamics3 {
  enum { P_THRESH, P_ATTACK, P_RELEASE, P_AMOUNT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bez[7];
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
  static inline float dy3Sine(float x) {
    x = x > 2.305929007734908f ? 2.305929007734908f : (x < -2.305929007734908f ? -2.305929007734908f : x);
    const float a2 = x * x; float e = x * a2;
    x -= e / 6.0f; e *= a2; x += e / 69.0f; e *= a2; x -= e / 2530.08f; e *= a2; x += e / 224985.6f; e *= a2; x -= e / 9979200.0f;
    return x;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float thresh = s->p[P_THRESH]; (void)thresh;
    const float attack = s->p[P_ATTACK]; (void)attack;
    const float release = s->p[P_RELEASE]; (void)release;
    const float amount = s->p[P_AMOUNT]; (void)amount;
    const float bezThresh = (thresh + 0.6180339887498949f) * (thresh + 0.6180339887498949f) * 1.6180339887498949f;
    const float sqrThresh = sqrtf(bezThresh);
    const float sc = 2.0f / powf(overallscale, 0.5f - (overallscale - 1.0f) * 0.0375f);
    float a4 = (1.0f - attack) * 0.4f; a4 *= a4; a4 *= a4;
    float bezRez = a4 / overallscale; if (bezRez < 0.0001f) bezRez = 0.0001f;
    bezRez /= sc;
    int stepped = 999999; if (bezRez > 0.000001f) stepped = (int)(1.0f / bezRez);
    bezRez = 0.99999999f / (float)stepped;
    const float bezTrim = 1.0f - bezRez * ((float)stepped / (stepped + 1.0f));
    float r4 = (1.0f - release) * 0.4f; r4 *= r4; r4 *= r4;
    float sloRez = r4 / overallscale; if (sloRez < 0.00001f) sloRez = 0.00001f;
    sloRez /= sc;
    const float invDry = powf(1.0f - fabsf(amount), 1.6180339887498949f);
    const bool compress = amount > -0.000002f;
    const bool bypass = bezThresh > 4.236f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (!bypass) {
        float* b = z.bez;
        const float dryL = l, dryR = r;
        if (compress) { l *= b[6] / bezThresh; r *= b[6] / bezThresh; }
        else { l /= bezThresh; r /= bezThresh; }
        float ctrl = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
        const float cap = sqrThresh * b[6] * 0.6180339887498949f; if (ctrl > cap) ctrl = cap;
        b[5] -= sloRez; if (b[5] < ctrl) b[5] = ctrl;
        b[3] += b[5] * bezRez;
        b[4] += bezRez;
        if (b[4] > bezTrim) { b[4] = 0.0f; b[2] = b[1]; b[1] = b[0]; b[0] = b[3]; b[3] = 0.0f; }
        const float X = b[4];
        float cmp = b[1] + b[2] * (1.0f - X) * (1.0f - X) + b[1] * 2.0f * (1.0f - X) * X + b[0] * X * X;
        b[6] = 1.0f - (cmp < 0.9999f ? cmp : 0.9999f);
        const float keep = invDry * (1.0f - b[6] * (1.0f - invDry));
        if (compress) {
          l = dy3Sine(l * (1.0f - invDry) * b[6] * bezThresh) + dryL * keep;
          r = dy3Sine(r * (1.0f - invDry) * b[6] * bezThresh) + dryR * keep;
        } else {
          l = dy3Sine(l / (0.1f + bezThresh) * (1.0f - invDry) / b[6]) + dryL * keep;
          r = dy3Sine(r / (0.1f + bezThresh) * (1.0f - invDry) / b[6]) + dryR * keep;
        }
      }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
