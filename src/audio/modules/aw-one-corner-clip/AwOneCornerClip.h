#pragma once
/* ONECORNERCLIP (MESURES §417) — Airwindows' OneCornerClip (Chris Johnson, MIT: LICENSE), as an EFFECT of the
 * card: a safety clipper with one soft corner — over a threshold, the sample leans from the previous one toward
 * the threshold by « Voicing » (the golden ratio by default), each polarity its own threshold. An EXTERNAL (Gaël
 * 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither; its knobs as it displays them (input in dB,
 * thresholds in dB). As written, the dry input passes untouched while nothing clips and the input gain is 0 dB. */
#include <math.h>
#include <new>
#include <stdint.h>
#include "../Module.h"

struct AwOneCornerClip {
  enum { P_INPUT, P_POS, P_NEG, P_VOICING, P_WET, P_COUNT };
  struct State { float p[P_COUNT]; float rate; float lastL, lastR; };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    return s;
  }
  static void clear(void* h) { State* s = static_cast<State*>(h); s->lastL = s->lastR = 0.0f; }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float overallscale = s->rate / 44100.0f;
    const float inputGain = powf(10.0f, s->p[P_INPUT] / 20.0f);
    const float posThr = powf(10.0f, s->p[P_POS] / 20.0f);
    const float negThr = -powf(10.0f, s->p[P_NEG] / 20.0f);
    float voicing = s->p[P_VOICING];
    if (voicing > 0.6179f && voicing < 0.6181f) voicing = 0.618033988749894848f;
    voicing /= overallscale;
    if (voicing < 0.0f) voicing = 0.0f;
    if (voicing > 1.0f) voicing = 1.0f;
    const float inverseHardness = 1.0f - voicing;
    const float wet = s->p[P_WET];
    float posTL = posThr, posTR = posThr, negTL = negThr, negTR = negThr;   // per block, as the plugin's
    bool engage = false;
    for (int i = 0; i < frames; i++) {
      const float dryL = in[0][i], dryR = in[1][i];
      float l = dryL, r = dryR;
      if (inputGain != 1.0f) { l *= inputGain; r *= inputGain; engage = true; }
      else engage = false;
      if (l > posTL) { l = s->lastL * voicing + posThr * inverseHardness; posTL = l; engage = true; } else posTL = posThr;
      if (r > posTR) { r = s->lastR * voicing + posThr * inverseHardness; posTR = r; engage = true; } else posTR = posThr;
      if (l < negTL) { l = s->lastL * voicing + negThr * inverseHardness; negTL = l; engage = true; } else negTL = negThr;
      if (r < negTR) { r = s->lastR * voicing + negThr * inverseHardness; negTR = r; engage = true; } else negTR = negThr;
      s->lastL = l; s->lastR = r;
      if (wet != 1.0f) { l = l * wet + dryL * (1.0f - wet); r = r * wet + dryR * (1.0f - wet); }
      if (!engage) { l = dryL; r = dryR; }
      out[0][i] = l;
      out[1][i] = r;
    }
  }
};
