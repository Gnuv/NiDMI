#pragma once
/* TAPEFAT (MESURES §425) — Airwindows' TapeFat (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: the fat of tape: an average over up to thirty-two taps at prime spacings, added (fat) or taken
 * away (lean).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTapeFat {
  enum { P_LEAN_FAT, P_DEPTH, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    int32_t pL[258], pR[258]; int gc;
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
    const float lean_fat = s->p[P_LEAN_FAT]; (void)lean_fat;
    const float depth = s->p[P_DEPTH]; (void)depth;
    static const uint8_t kTap[33] = {0, 1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97, 101, 103, 107, 109, 113, 127};
    const float wet = fabsf(lean_fat);
    const int fatness = (int)floorf((depth * 29.0f) + 3.0f);
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      if (z.gc < 0 || z.gc > 128) z.gc = 128;
      const int count = z.gc;
      const float cl = l > 8.0f ? 8.0f : (l < -8.0f ? -8.0f : l), cr = r > 8.0f ? 8.0f : (r < -8.0f ? -8.0f : r);
      int32_t sL = z.pL[count + 128] = z.pL[count] = (int32_t)(cl * 8388608.0f);
      int32_t sR = z.pR[count + 128] = z.pR[count] = (int32_t)(cr * 8388608.0f);
      for (int k = fatness; k >= 1; k--) { sL += z.pL[count + kTap[k]]; sR += z.pR[count + kTap[k]]; }
      const float fL = ((float)(sL / fatness + 1) / 8388608.0f) * wet, fR = ((float)(sR / fatness + 1) / 8388608.0f) * wet;
      if (lean_fat < 0.0f) { l -= fL; r -= fR; } else { l = l * (1.0f - wet) + fL; r = r * (1.0f - wet) + fR; }
      z.gc--;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
