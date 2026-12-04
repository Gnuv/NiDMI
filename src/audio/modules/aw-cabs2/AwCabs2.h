#pragma once
/* CABS2 (MESURES §417) — Airwindows' Cabs2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the speaker
 * cabinet reduced to its two slopes — a low-pass of 13 stacked smoothing stages and a high-pass of 21 subtracted
 * ones, each "position + angle", the cabinet's soft corners. An EXTERNAL (Gaël 04/12). Ported by
 * AIRWINDOWS_CATALOGUE §3: float (its §3.1 fragility: recursive stages at a low corner — they are one-pole
 * smoothers here, not biquads), powf once a block, the rate the card's. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwCabs2 {
  enum { P_LOWPASS, P_HIPASS, P_COUNT };
  struct Stage { float pos, angle; };
  struct State {
    float p[P_COUNT]; float rate;
    Stage hL[23], hR[23], lL[15], lR[15];
    bool hBypass, lBypass;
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
    memset(s->hL, 0, sizeof s->hL); memset(s->hR, 0, sizeof s->hR);
    memset(s->lL, 0, sizeof s->lL); memset(s->lR, 0, sizeof s->lR);
    s->hBypass = s->lBypass = false;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  // One stage: its angle follows, its position glides; `x` becomes the stage's output.
  static inline void stage(Stage& g, float& x, float f) {
    g.angle = g.angle * (1.0f - f) + (x - g.pos) * f;
    x = (g.pos + g.angle * f) * (1.0f - f) + x * f;
    g.pos = (g.pos + g.angle * f) * (1.0f - f) + x * f;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float overallscale = s->rate / 44100.0f;
    const float a = s->p[P_LOWPASS];
    const float lFreq = powf(a > 0.002f ? a : 0.002f, overallscale);
    const float hFreq = powf(s->p[P_HIPASS], overallscale + 2.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (hFreq > 0.0f) {
        float lowL = l, lowR = r;
        for (int c = 0; c < 21; c++) {
          stage(s->hL[c], lowL, hFreq); l -= lowL * (1.0f / 21.0f);
          stage(s->hR[c], lowR, hFreq); r -= lowR * (1.0f / 21.0f);
        }
        s->hBypass = false;
      } else if (!s->hBypass) {
        s->hBypass = true;
        memset(s->hL, 0, sizeof s->hL); memset(s->hR, 0, sizeof s->hR);
      }
      if (lFreq < 1.0f) {
        for (int c = 0; c < 13; c++) { stage(s->lL[c], l, lFreq); stage(s->lR[c], r, lFreq); }
        s->lBypass = false;
      } else if (!s->lBypass) {
        s->lBypass = true;
        memset(s->lL, 0, sizeof s->lL); memset(s->lR, 0, sizeof s->lR);
      }
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
