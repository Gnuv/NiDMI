#pragma once
/* WIDER (MESURES §417) — Airwindows' Wider (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a mid/side
 * widener — « Largeur » and « Centre » saturate (> 0) or starve (< 0) the side and the mid, and their difference
 * delays one against the other by a few samples (a Haas offset, interpolated). An EXTERNAL (Gaël 04/12). Ported by
 * AIRWINDOWS_CATALOGUE §3: float, sinf/cosf, its line (4 099 floats) in the PSRAM create() is given. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwWider {
  enum { P_WIDTH, P_CENTER, P_WET, P_COUNT };
  struct State { float p[P_COUNT]; float rate; int count; float line[4099]; };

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
    memset(s->line, 0, sizeof s->line);
    s->count = 0;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline float density(float x, float d) {             // its "High Impact" saturation or starvation
    const float amount = fabsf(d);
    float b = fabsf(x) * 1.57079633f;
    if (b > 1.57079633f) b = 1.57079633f;
    b = d > 0.0f ? sinf(b) : 1.0f - cosf(b);
    return x > 0.0f ? x * (1.0f - amount) + b * amount : x * (1.0f - amount) - b * amount;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float overallscale = s->rate / 44100.0f;
    const float side_d = s->p[P_WIDTH], mid_d = s->p[P_CENTER];
    const float wet = s->p[P_WET] * 0.5f;
    float offset = (side_d - mid_d) * 0.5f;
    offset = offset > 0.0f ? sinf(offset) : (offset < 0.0f ? -sinf(-offset) : 0.0f);
    const float o2 = offset * offset;
    offset = -(o2 * o2 * 20.0f * overallscale);
    const int nearIdx = (int)floorf(fabsf(offset));
    const float farLevel = fabsf(offset) - (float)nearIdx;
    const int farIdx = nearIdx + 1;
    const float nearLevel = 1.0f - farLevel;
    float* p = s->line;
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      float mid = dryL + dryR, side = dryL - dryR;
      if (side_d != 0.0f) side = density(side, side_d);
      if (mid_d != 0.0f) mid = density(mid, mid_d);
      if (s->count < 1 || s->count > 2048) s->count = 2048;
      if (offset > 0.0f) {                                     // as written: offset is never > 0
        p[s->count + 2048] = p[s->count] = mid;
        mid = p[s->count + nearIdx] * nearLevel + p[s->count + farIdx] * farLevel;
      }
      if (offset < 0.0f) {
        p[s->count + 2048] = p[s->count] = side;
        side = p[s->count + nearIdx] * nearLevel + p[s->count + farIdx] * farLevel;
      }
      s->count -= 1;
      out[0][i] = dryL * (1.0f - wet) + (mid + side) * wet;
      out[1][i] = dryR * (1.0f - wet) + (mid - side) * wet;
    }
  }
};
