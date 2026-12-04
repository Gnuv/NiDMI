#pragma once
/* TREMOSQUARE (MESURES §417) — Airwindows' TremoSquare (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a
 * square tremolo that mutes or opens each channel only at its zero crossings — no click, no crosstalk. An EXTERNAL
 * (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, its rate scaled to the card's. */
#include <math.h>
#include <new>
#include <stdint.h>
#include "../Module.h"

struct AwTremoSquare {
  enum { P_FREQ, P_WET, P_COUNT };
  struct State { float p[P_COUNT]; float rate; float osc; bool polL, muteL, polR, muteR; };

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
    s->osc = 0.0f;
    s->polL = s->muteL = s->polR = s->muteR = false;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline void gate(float x, bool& pol, bool& mute, float osc) {
    if (x < 0.0f) { if (pol) mute = (osc < 0.5f); pol = false; }
    else          { if (!pol) mute = (osc < 0.5f); pol = true; }
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float overallscale = s->rate / 44100.0f;
    const float a = s->p[P_FREQ], a2 = a * a;
    const float increment = a2 * a2 / (50.0f * overallscale);
    const float wet = s->p[P_WET];
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      s->osc += increment; if (s->osc > 1.0f) s->osc = 0.0f;
      gate(dryL, s->polL, s->muteL, s->osc);
      gate(dryR, s->polR, s->muteR, s->osc);
      float l = s->muteL ? 0.0f : dryL, r = s->muteR ? 0.0f : dryR;
      if (wet != 1.0f) { l = l * wet + dryL * (1.0f - wet); r = r * wet + dryR * (1.0f - wet); }
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
