#pragma once
/* PURESTDRIVE (MESURES §417) — Airwindows' PurestDrive (Chris Johnson, MIT: LICENSE), as an EFFECT of the card:
 * a sine saturation blended by the signal itself — it saturates less when the previous sample was quiet or of the
 * other polarity, which lets the highs through. An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float,
 * sinf, no fpd dither; its denormal guard kept, with a constant. */
#include <math.h>
#include <new>
#include <stdint.h>
#include "../Module.h"

struct AwPurestDrive {
  enum { P_DRIVE, P_COUNT };
  struct State { float p[P_COUNT]; float prevL, prevR; };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int /*sampleRate*/, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    return s;
  }
  static void clear(void* h) { State* s = static_cast<State*>(h); s->prevL = s->prevR = 0.0f; }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline float drive(float x, float& prev, float intensity) {
    if (fabsf(x) < 1.18e-23f) x = 1.18e-17f;
    const float dry = x;
    const float sat = sinf(x);
    const float apply = (fabsf(prev + sat) * 0.5f) * intensity;
    prev = sinf(dry);
    return dry * (1.0f - apply) + sat * apply;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float intensity = s->p[P_DRIVE];
    for (int i = 0; i < frames; i++) {
      out[0][i] = drive(in[0][i], s->prevL, intensity);
      out[1][i] = drive(in[1][i], s->prevR, intensity);
    }
  }
};
