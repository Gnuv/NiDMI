#pragma once
/* RESEQ (MESURES §417) — Airwindows' ResEQ (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: eight resonant
 * peaks summed into one 59-tap FIR kernel — no filter state to blow up, whatever the settings. An EXTERNAL (Gaël
 * 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, sinf/cosf; the unrolled taps are loops. As upstream, each
 * compute() rebuilds two of the kernel's 59 frames (a knob is heard whole after 30 blocks), and its left and right
 * kernels being the same, one is kept. All eight at 0 the kernel is silence: only the dry signal passes. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwResEq {
  enum { P_R1, P_R2, P_R3, P_R4, P_R5, P_R6, P_R7, P_R8, P_DRY_WET, P_COUNT };
  static constexpr int TAPS = 60;                    // frames 1..59 used, as upstream
  struct State {
    float p[P_COUNT]; float rate;
    float bL[TAPS], bR[TAPS];
    float f[TAPS];
    int framenumber;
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
    memset(s->bL, 0, sizeof s->bL); memset(s->bR, 0, sizeof s->bR); memset(s->f, 0, sizeof s->f);
    s->framenumber = 0;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void frame(State* s, const float* fr, const float* v) {
    if (++s->framenumber > 59) s->framenumber = 1;
    const float n = (float)s->framenumber;
    const float falloff = sinf(n / 19.098992f);
    float k = 0.0f;
    for (int j = 0; j < 8; j++) {
      const float a = n * fr[j];
      k += (a < 1.57079633f ? sinf(a * 2.0f) : cosf(a)) * falloff * v[j];
    }
    s->f[s->framenumber] = k;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float overallscale = s->rate / 44100.0f;
    float fr[8], v[8];
    for (int j = 0; j < 8; j++) {
      const float x = s->p[P_R1 + j];
      fr[j] = x * x;
      v[j] = (x + 0.2f) / overallscale;
    }
    frame(s, fr, v); frame(s, fr, v);
    const float wet = s->p[P_DRY_WET];
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      memmove(s->bL + 1, s->bL, 59 * sizeof(float)); s->bL[0] = dryL;
      memmove(s->bR + 1, s->bR, 59 * sizeof(float)); s->bR[0] = dryR;
      float l = 0.0f, r = 0.0f;
      for (int t = 1; t < TAPS; t++) { l += s->bL[t] * s->f[t]; r += s->bR[t] * s->f[t]; }
      l /= 12.0f; r /= 12.0f;
      out[0][i] = l * wet + dryL * (1.0f - wet);
      out[1][i] = r * wet + dryR * (1.0f - wet);
    }
  }
};
