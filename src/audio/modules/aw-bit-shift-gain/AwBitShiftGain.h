#pragma once
/* BITSHIFTGAIN (MESURES §417) — Airwindows' BitShiftGain (Chris Johnson, 2016, MIT: LICENSE), as an EFFECT of the
 * card: a gain in powers of two, ±16 bits — the only gain that never touches a sample's mantissa. An EXTERNAL
 * (Gaël 04/12: « tout en externals »). Ported by the recipe of AIRWINDOWS_CATALOGUE §3: « Gain » is its display
 * (bits), not its 0-1 knob — from −16 to +4 only: its +16 (×65 536, +96 dB) only clips on a card's output. */
#include <math.h>
#include <new>
#include <stdint.h>
#include "../Module.h"

struct AwBitShiftGain {
  enum { P_BITS, P_COUNT };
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
    int bits = (int)lrintf(s->p[P_BITS]);
    if (bits < -16) bits = -16;
    if (bits > 4) bits = 4;
    float gain = 1.0f;                     // 2^bits, exact (ldexpf is not among the imports)
    for (int b = 0; b < bits; b++) gain *= 2.0f;
    for (int b = 0; b > bits; b--) gain *= 0.5f;
    for (int i = 0; i < frames; i++) {
      out[0][i] = in[0][i] * gain;
      out[1][i] = in[1][i] * gain;
    }
  }
};
