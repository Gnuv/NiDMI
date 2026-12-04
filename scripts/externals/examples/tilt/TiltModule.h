#pragma once
/* TILT — a C++ external of its own (MESURES §408), the example of scripts/externals/build.sh for a module
 * written by hand: a tilt equaliser, one pole split at `freq`: below it the lows, above it the highs,
 * one raised as the other is lowered by `tilt` dB. The static operations Module.h asks of a class
 * (MODULES_PORTAGE.md §2), all its state in the memory create() receives; no allocation, no double. */
#include <new>
#include <math.h>
#include "Module.h"

struct TiltModule {
  struct State {
    float tilt = 0, freq = 800, mix = 1;   // the parameters, in module.json's order
    float sr = 48000, a = 0, lo = 1, hi = 1;
    float z[2] = {0, 0};
    void update() {
      a = expf(-2.0f * 3.14159265f * freq / sr);
      lo = powf(10.0f, -tilt / 40.0f);       // half of the tilt each way, in dB
      hi = powf(10.0f, tilt / 40.0f);
    }
  };
  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->sr = (float)sampleRate;
    for (uint8_t i = 0; i < self.paramCount && i < 3; i++) set(s, i, self.params[i].def);
    return s;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    for (int c = 0; c < 2; c++) {
      float z = s->z[c];
      for (int n = 0; n < frames; n++) {
        const float x = in[c][n];
        z = x + s->a * (z - x);              // the lows
        const float y = s->lo * z + s->hi * (x - z);
        out[c][n] = x + s->mix * (y - x);
      }
      s->z[c] = z;
    }
  }
  static void clear(void* h) { State* s = static_cast<State*>(h); s->z[0] = s->z[1] = 0; }
  static void set(void* h, uint8_t i, float v) {
    State* s = static_cast<State*>(h);
    if (i == 0) s->tilt = v; else if (i == 1) s->freq = v; else if (i == 2) s->mix = v;
    s->update();
  }
  static constexpr uint32_t bytes() { return (uint32_t)sizeof(State); }
};
