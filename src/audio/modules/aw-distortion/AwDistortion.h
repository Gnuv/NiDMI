#pragma once
/* DISTORTION (MESURES §426) — Airwindows' Distortion (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Distortion: five distortions to choose — Density, Drive, Spiral, Mojo, Dyno — between averaging
 * stages that grow with the sample rate.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDistortion {
  enum { P_INPUT, P_MODE, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pIn[2][9], pOut[2][9];
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    float keep[P_COUNT]; memcpy(keep, s->p, sizeof keep);
    const float rate = s->rate;
    new (s) State();                     // the state from zero, then upstream's starting values
    memcpy(s->p, keep, sizeof keep); s->rate = rate;
    State& z = *s; (void)z;

  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float mode = s->p[P_MODE]; (void)mode;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int stages = (int)floorf(s->rate / 25000.0f); if (stages > 8) stages = 8;
    const float inG = powf(10.0f, ((input - 0.5f) * 24.0f) / 20.0f), outG = powf(10.0f, ((output - 0.5f) * 24.0f) / 20.0f);
    const int md = (int)lrintf(mode);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float d = io[c]; float x = d * inG;
        for (int k = 0; k < stages; k++) { const float t = (x + z.pIn[c][k]) * 0.5f; z.pIn[c][k] = x; x = t; }
        switch (md) {
          case 0: x = sinf(x > 1.570796327f ? 1.570796327f : (x < -1.570796327f ? -1.570796327f : x)); break;
          case 1: x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
                  x -= x * (fabsf(x) * 0.6f) * (fabsf(x) * 0.6f); x *= 1.5f; break;
          case 2: x = x > 1.2533141373155f ? 1.2533141373155f : (x < -1.2533141373155f ? -1.2533141373155f : x);
                  x = sinf(x * fabsf(x)) / (fabsf(x) == 0.0f ? 1.0f : fabsf(x)); break;
          case 3: { const float mj = powf(fabsf(x), 0.25f); if (mj > 0.0f) x = (sinf(x * mj * 1.570796327f) / mj) * 0.987654321f; } break;
          default: { const float dy = powf(fabsf(x), 4.0f); if (dy > 0.0f) x = (sinf(x * dy) / dy) * 1.1654321f; } break;
        }
        for (int k = 1; k < stages / 2; k++) { const float t = (x + z.pOut[c][k]) * 0.5f; z.pOut[c][k] = x; x = t; }
        if (outG != 1.0f) x *= outG;
        io[c] = dry_wet != 1.0f ? (x * dry_wet) + (d * (1.0f - dry_wet)) : x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
