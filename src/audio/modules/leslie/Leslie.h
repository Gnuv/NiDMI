#pragma once
/* LESLIE — the organ's rotary cabinet for any sound (../organ/Rotary.h), with its preamplifier. */
#include "../Module.h"
#include "../organ/Rotary.h"

struct Leslie {
  enum { P_SPEED, P_SLOW, P_FAST, P_INERTIA, P_HORN, P_DRUM, P_WIDTH, P_DOPPLER, P_DEPTH, P_DRIVE, P_COUNT };
  struct State { Rotary rotary; float p[P_COUNT], drive, dcX, dcY; };
  static constexpr uint32_t bytes() { return sizeof(State); }
  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = static_cast<State*>(mem);
    memset(s, 0, sizeof *s);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->rotary.init((float)(sampleRate > 0 ? sampleRate : 48000));
    s->drive = s->p[P_DRIVE];
    return s;
  }
  static void clear(void* h) { State* s = static_cast<State*>(h); s->rotary.silence(); s->dcX = s->dcY = 0.0f; s->drive = s->p[P_DRIVE]; }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void compute(void* handle, int frames, float** in, float** out) {
    State* s = static_cast<State*>(handle);
    float x[Rotary::TICK];
    for (int at = 0; at < frames; at += Rotary::TICK) {
      const int n = frames - at < Rotary::TICK ? frames - at : Rotary::TICK;
      const float to = s->p[P_DRIVE], d = (to - s->drive) / (float)n;
      for (int i = 0; i < n; i++) {
        const float dry = 0.5f * (in[0][at + i] + in[1][at + i]) + 1e-15f;
        s->drive += d;
        float y = dry;
        if (s->drive > 0.0f) {
          const float a = dry * (1.0f + 11.0f * s->drive * s->drive);
          y += (kit::tanhFast(a + 0.12f * a * a) * (1.0f - 0.35f * s->drive) - dry) * (s->drive < 0.1f ? 10.0f * s->drive : 1.0f);
        }
        s->dcY = y - s->dcX + 0.9985f * s->dcY; s->dcX = y;
        x[i] = s->dcY;
      }
      s->drive = to;
      s->rotary.run(x, out[0] + at, out[1] + at, n, kit::option(s->p[P_SPEED], 3), s->p[P_SLOW], s->p[P_FAST], s->p[P_INERTIA], s->p[P_WIDTH], s->p[P_DOPPLER], s->p[P_DEPTH], s->p[P_HORN], s->p[P_DRUM]);
    }
  }
};
