#pragma once
/* CONSOLEMDBUSS (MESURES §425) — Airwindows' ConsoleMDBuss (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the ConsoleMD buss: Console7’s arcsine decode, then a slew clamp whose ceiling falls as the
 * signal rises (« sinew »), the master fader at three places.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsoleMDBuss {
  enum { P_MASTER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float sinew[2], gainA, gainB;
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
    z.gainA = z.gainB = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float master = s->p[P_MASTER]; (void)master;
    z.gainA = z.gainB; z.gainB = sqrtf(master); int mdn = frames;
    const float threshSinew = 0.5171104f / overallscale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float mdt = (float)mdn-- / (float)frames;
      const float gain = z.gainA * mdt + z.gainB * (1.0f - mdt);
      float x[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        if (gain < 1.0f) x[c] *= gain;
        float v = x[c] > 1.0f ? 1.0f : (x[c] < -1.0f ? -1.0f : x[c]);
        const float a = fabsf(v);
        v = (asinf(v * a) / (a == 0.0f ? 1.0f : a)) * 0.618033988749894848204586f + asinf(v) * 0.381966011250105f;
        if (gain < 1.0f) v *= gain;
        float t = v; const float clamp = v - z.sinew[c];
        if (z.sinew[c] > 1.0f) z.sinew[c] = 1.0f; if (z.sinew[c] < -1.0f) z.sinew[c] = -1.0f;
        const float sw = threshSinew * cosf(z.sinew[c]);
        if (clamp > sw) t = z.sinew[c] + sw;
        if (-clamp > sw) t = z.sinew[c] - sw;
        v = z.sinew[c] = t;
        if (gain < 1.0f) v *= gain;
        x[c] = v;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
