#pragma once
/* FASTDISTANCE (MESURES §417) — Airwindows' FastDistance (Chris Johnson, MIT: LICENSE), as an EFFECT of the card:
 * the sound of distance as an ultra-cheap low-pass — up to 52 stacked two-point averages, run at 44.1 kHz whatever
 * the rate (a point every 44 100/rate samples, interpolated between), the fraction of the next stage crossfaded.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float; its 52 named averagers (lsA…lsz, the
 * switch's fall-through) are an array, walked the same way — a stage brought into play starts from the current
 * sample, as written (from the previous count to the last), so that it does not pop. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFastDistance {
  enum { P_DISTANCE, P_COUNT };
  static constexpr int STAGES = 52;
  struct State {
    float p[P_COUNT]; float rate;
    float firstAvgL, firstAvgR;
    float sL[STAGES], sR[STAGES];
    int prevDistance;
    float pointCycle, pointAL, pointBL, pointAR, pointBR;
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->firstAvgL = s->firstAvgR = 0.0f;
    memset(s->sL, 0, sizeof s->sL); memset(s->sR, 0, sizeof s->sR);
    s->prevDistance = 0;
    s->pointCycle = s->pointAL = s->pointBL = s->pointAR = s->pointBR = 0.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline float run(State* s, float x, float& firstAvg, float* st, int steps, float frac) {
    const float firstDry = x;
    x += firstAvg; x *= 0.5f; firstAvg = x;
    x = firstDry * (1.0f - frac) + x * frac;
    if (s->prevDistance < steps) for (int k = s->prevDistance; k < STAGES; k++) st[k] = x;
    for (int k = steps - 1; k >= 0; k--) { x += st[k]; x *= 0.5f; st[k] = x; }
    return x;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float pointDerez = 44100.0f / s->rate;
    const float d = s->p[P_DISTANCE] * 7.28f;
    float distance = d * d;                                    // 0 to 52.9984
    int steps = (int)distance;
    if (steps > STAGES) steps = STAGES;
    distance -= (float)steps;
    for (int i = 0; i < frames; i++) {
      s->pointCycle += pointDerez;
      if (s->pointCycle > 0.9999999f) {
        const float l = run(s, in[0][i], s->firstAvgL, s->sL, steps, distance);
        const float r = run(s, in[1][i], s->firstAvgR, s->sR, steps, distance);
        if (s->prevDistance < steps) s->prevDistance = steps;
        s->pointAL = s->pointBL; s->pointBL = l;
        s->pointAR = s->pointBR; s->pointBR = r;
        s->pointCycle = 0.0f;
      }
      out[0][i] = s->pointAL + (s->pointBL - s->pointAL) * s->pointCycle;
      out[1][i] = s->pointAR + (s->pointBR - s->pointAR) * s->pointCycle;
    }
  }
};
