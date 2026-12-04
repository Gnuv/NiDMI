#pragma once
/* DEREZ (MESURES §417) — Airwindows' DeRez (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a smooth
 * sample-rate and bit-depth reducer — the held sample is interpolated and its edge softened, the quantization step
 * glides. An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither; and one change of
 * method, not of result: the quantization's loop (`while (offset > 0) offset -= step`, up to 2 000 turns a sample
 * at a fine step) is its closed form, x − step·⌈x/step⌉ (x − step·⌊x/step⌋ below 0). */
#include <math.h>
#include <new>
#include <stdint.h>
#include "../Module.h"

struct AwDeRez {
  enum { P_RATE, P_REZ, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float lastL, heldL, lastR, heldR, position, incA, incB;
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
    s->lastL = s->heldL = s->lastR = s->heldR = s->position = s->incA = s->incB = 0.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline float quantize(float x, float step) {
    if (x > 0.0f) x -= x - step * ceilf(x / step);
    if (x < 0.0f) x -= x - step * floorf(x / step);
    return x * (1.0f - step);
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float overallscale = s->rate / 44100.0f;
    const float a = s->p[P_RATE];
    float targetA = a * a * a + 0.0005f;
    if (targetA > 1.0f) targetA = 1.0f;
    const float soften = (1.0f + targetA) * 0.5f;
    const float b = 1.0f - s->p[P_REZ];
    const float targetB = b * b * b / 3.0f;
    targetA /= overallscale;
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      s->incA = (s->incA * 999.0f + targetA) / 1000.0f;
      s->incB = (s->incB * 999.0f + targetB) / 1000.0f;
      s->position += s->incA;
      float l = s->heldL, r = s->heldR;
      if (s->position > 1.0f) {
        s->position -= 1.0f;
        s->heldL = s->lastL * s->position + dryL * (1.0f - s->position);
        l = l * (1.0f - soften) + s->heldL * soften;
        s->heldR = s->lastR * s->position + dryR * (1.0f - s->position);
        r = r * (1.0f - soften) + s->heldR * soften;
      }
      if (s->incB > 0.0005f) { l = quantize(l, s->incB); r = quantize(r, s->incB); }
      s->lastL = dryL;
      s->lastR = dryR;
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
