#pragma once
/* CONSOLE0CHANNEL (MESURES §423) — Airwindows' Console0Channel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the channel of Console0, the minimal console: a two-point average, a volume and pan by bits,
 * a parabolic saturation, another average.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsole0Channel {
  enum { P_VOL, P_PAN, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float avgA[2], avgB[2];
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
  static inline void bitPan(float vol, float pan, float& gl, float& gr) {   // gains by whole bit shifts, as upstream
    const float g = vol * 0.5f + 0.05f;
    const int bits = (int)floorf(1.0f / g);
    int sl = bits - 3, sr = bits - 3;
    const float pc = pan * 2.0f - 1.0f;
    const float att = 1.0f - fabsf(pc);
    int panBits = 20; if (att > 0.0f) panBits = (int)floorf(1.0f / att);
    if (pc > 0.25f) sl += panBits;
    if (pc < -0.25f) sr += panBits;
    sl = sl < -2 ? -2 : (sl > 17 ? 17 : sl); sr = sr < -2 ? -2 : (sr > 17 ? 17 : sr);
    gl = sl == 17 ? 0.0f : exp2f((float)-sl);
    gr = sr == 17 ? 0.0f : exp2f((float)-sr);
  }
  static inline float shape(float x) {
    x = x > 1.4137166941154f ? 1.4137166941154f : (x < -1.4137166941154f ? -1.4137166941154f : x);
    return x > 0.0f ? (x / 2.0f) * (2.8274333882308f - x) : -(x / -2.0f) * (2.8274333882308f + x);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float vol = s->p[P_VOL]; (void)vol;
    const float pan = s->p[P_PAN]; (void)pan;
    float gl, gr; bitPan(vol, pan, gl, gr);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float g[2] = {gl, gr};
      for (int c = 0; c < 2; c++) {
        float t = x[c]; x[c] = (x[c] + z.avgA[c]) * 0.5f; z.avgA[c] = t;
        x[c] = shape(x[c] * g[c]);
        t = x[c]; x[c] = (x[c] + z.avgB[c]) * 0.5f; z.avgB[c] = t;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
