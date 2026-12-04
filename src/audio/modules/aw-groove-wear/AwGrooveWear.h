#pragma once
/* GROOVEWEAR (MESURES §425) — Airwindows' GrooveWear (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the wear of a record groove: the slope of the signal averaged over up to twenty samples,
 * in up to four passes — treble softened the way a stylus does.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGrooveWear {
  enum { P_WEAR, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float mid[4][2][21], prev[4][2];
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
  // GrooveWear: up to four passes of a 20-tap averaging of the slope, the « wear » of a stylus; each pass mixed in turn.
  static inline float gwStage(float x, float* mid, float& prev, const float* f, float wet) {
    for (int k = 19; k > 0; k--) mid[k] = mid[k - 1];
    const float slope = x - prev;
    mid[0] = slope;
    float acc = slope * f[0];
    for (int k = 1; k < 20; k++) acc += mid[k] * f[k];
    prev = x;
    const float y = x - (slope - acc);
    return y * wet + x * (1.0f - wet);
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float wear = s->p[P_WEAR]; (void)wear;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float wearScale = (wear * wear * 19.0f) + 1.0f;
    float fMid[20]; float gain = wearScale;
    for (int k = 0; k < 20; k++) { if (gain > 1.0f) { fMid[k] = 1.0f; gain -= 1.0f; } else { fMid[k] = gain; gain = 0.0f; } fMid[k] /= wearScale; }
    float wet[4] = {1.0f, 1.0f, 1.0f, dry_wet * 4.0f};
    if (wet[3] < 1.0f) { wet[0] = wet[3]; wet[1] = wet[2] = wet[3] = 0.0f; }
    else if (wet[3] < 2.0f) { wet[1] = wet[3] - 1.0f; wet[2] = wet[3] = 0.0f; }
    else if (wet[3] < 3.0f) { wet[2] = wet[3] - 2.0f; wet[3] = 0.0f; }
    else wet[3] -= 3.0f;
    for (int k = 0; k < 4; k++) wet[k] *= 0.5f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      for (int s = 0; s < 4; s++) if (wet[s] > 0.0f) {
        l = gwStage(l, z.mid[s][0], z.prev[s][0], fMid, wet[s]);
        r = gwStage(r, z.mid[s][1], z.prev[s][1], fMid, wet[s]);
      }
      out[0][i] = l; out[1][i] = r;
    }
  }
};
