#pragma once
/* PITCHNASTY (MESURES §417) — Airwindows' PitchNasty (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the
 * crude pitch shifter — a line read at another speed, its window the period of the « Grind » note, the splice
 * smeared by a decaying crossfade; feedback for the rising/falling spirals. An EXTERNAL (Gaël 04/12). Ported by
 * AIRWINDOWS_CATALOGUE §3: float lines (2 × 10 002, 80 KB in the PSRAM create() is given), the knobs as it displays
 * them (note and grind in semitones, bend ±12). */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPitchNasty {
  enum { P_NOTE, P_BEND, P_GRIND, P_FEEDBACK, P_OUTPUT, P_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    int inCount; float outCount; bool switchTransition;
    float switchL, switchR, fbL, fbR;
    float dL[10002], dR[10002];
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
    memset(s->dL, 0, sizeof s->dL); memset(s->dR, 0, sizeof s->dR);
    s->inCount = 1; s->outCount = 1.0f; s->switchTransition = false;
    s->switchL = s->switchR = s->fbL = s->fbR = 0.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline int at(int c, int w) { return c - (c > w ? w + 1 : 0); }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float note = floorf(s->p[P_NOTE] + 0.5f), bend = s->p[P_BEND];
    const float speed = exp2f((note + bend) / 12.0f);
    const float grindRef = s->rate / 261.6f;                   // samples per middle C cycle
    const float grindNote = exp2f(floorf(s->p[P_GRIND] + 0.5f) / 12.0f);
    float width = grindRef / grindNote;
    if (width > 9990.0f) width = 9990.0f;
    const int arrayWidth = (int)floorf(width);
    const float feedback = s->p[P_FEEDBACK], trim = s->p[P_OUTPUT], wet = s->p[P_WET];
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      float l = dryL + s->fbL * feedback, r = dryR + s->fbR * feedback;
      if (fabsf(s->fbL) > 1.0f) l /= fabsf(s->fbL);
      if (fabsf(s->fbR) > 1.0f) r /= fabsf(s->fbR);
      s->dL[s->inCount] = l;
      s->dR[s->inCount] = r;
      s->inCount++;
      s->outCount += speed;
      if (s->outCount > s->inCount && s->switchTransition) { s->switchL = s->switchR = 1.0f; s->switchTransition = false; }
      if (s->inCount > width) s->inCount = (int)((float)s->inCount - width);
      if (s->outCount > width) { s->outCount -= width; s->switchTransition = true; }
      const int c = (int)floorf(s->outCount);
      const float frac = s->outCount - (float)c;
      l = s->dL[at(c, arrayWidth)] * (1.0f - frac) + s->dL[at(c + 1, arrayWidth)] * frac;
      r = s->dR[at(c, arrayWidth)] * (1.0f - frac) + s->dR[at(c + 1, arrayWidth)] * frac;
      const float nowL = s->dL[s->inCount], nowR = s->dR[s->inCount];
      if (s->switchL > fabsf(l - nowL) * 2.0f) s->switchL = s->switchL * 0.5f + fabsf(l - nowL);
      if (s->switchR > fabsf(r - nowR) * 2.0f) s->switchR = s->switchR * 0.5f + fabsf(r - nowR);
      l = nowL * s->switchL + l * (1.0f - s->switchL);
      r = nowR * s->switchR + r * (1.0f - s->switchR);
      s->fbL = l; s->fbR = r;
      if (trim != 1.0f) { l *= trim; r *= trim; }
      if (wet != 1.0f) { l = l * wet + dryL * (1.0f - wet); r = r * wet + dryR * (1.0f - wet); }
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
