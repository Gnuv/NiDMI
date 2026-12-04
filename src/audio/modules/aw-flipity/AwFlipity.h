#pragma once
/* FLIPITY (MESURES §417) — Airwindows' Flipity (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: inverts
 * the polarity of a channel, of both, swaps them, or swaps and inverts ("swip"). An EXTERNAL (Gaël 04/12). */
#include <math.h>
#include <new>
#include <stdint.h>
#include "../Module.h"

struct AwFlipity {
  enum { P_MODE, P_COUNT };
  struct State { float p[P_COUNT]; };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int /*sampleRate*/, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    return s;
  }
  static void clear(void* /*h*/) {}
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const int mode = (int)lrintf(s->p[P_MODE]);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i], t;
      switch (mode) {
        case 1: l = -l; break;                               // Flip L
        case 2: r = -r; break;                               // Flip R
        case 3: l = -l; r = -r; break;                       // Flip LR
        case 4: t = l; l = r; r = t; break;                  // Swap LR
        case 5: t = l; l = -r; r = t; break;                 // Swip L
        case 6: t = l; l = r; r = -t; break;                 // Swip R
        case 7: t = l; l = -r; r = -t; break;                // Swip LR
        default: break;                                      // Dry
      }
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
