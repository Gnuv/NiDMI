#pragma once
/* WARPS FX — the module as it is patched: what comes in modulates its inner oscillator, or the left input the right one.
 * One dial goes from the cross-fade to the vocoder. The chain's sound is made mono; both sides give the same. */
#include "warps/WarpsCore.h"

struct WarpsFx {
  enum { P_ALGO, P_TIMBRE, P_CARRIER, P_FREQ, P_LEVEL1, P_LEVEL2, P_MIX, P_OUTPUT, P_COUNT };
  static constexpr int BLOCK = WarpsCore::BLOCK;
  struct State {
    WarpsCore core; WarpsOsc osc;
    float p[P_COUNT], rate, gate[2], mix, out;
    float inL[BLOCK], inR[BLOCK], ready[BLOCK];
    int at;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }
  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = new (mem) State;
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->core.clear(s->rate); s->osc.clear(11); s->gate[0] = s->gate[1] = 0.0f; s->mix = s->p[P_MIX]; s->out = kit::decibels(s->p[P_OUTPUT]); s->at = 0;
    memset(s->inL, 0, sizeof s->inL); memset(s->inR, 0, sizeof s->inR); memset(s->ready, 0, sizeof s->ready);
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void compute(void* handle, int frames, float** in, float** out) {
    State* s = static_cast<State*>(handle);
    /* The vocoder ends in a limiter that brings any input to one level: this is where it is turned down. */
    const float per = 1.0f / (float)(frames > 0 ? frames : 1), dm = (s->p[P_MIX] - s->mix) * per;
    const float dv = (kit::decibels(s->p[P_OUTPUT]) - s->out) * per;
    for (int i = 0; i < frames; i++) {
      const float l = in[0][i], r = in[1][i], w = s->ready[s->at] * s->out;
      s->inL[s->at] = l; s->inR[s->at] = r; s->mix += dm; s->out += dv;
      out[0][i] = l + (w - l) * s->mix; out[1][i] = r + (w - r) * s->mix;
      if (++s->at == BLOCK) { s->at = 0; render(s); }
    }
  }
  static void hush(float& level, float* x) {                    // the module's noise gate
    for (int i = 0; i < BLOCK; i++) {
      const float e = x[i] * x[i] - level;
      level += e * (e > 0.0f ? 0.1f : 0.0001f) + 1e-18f;
      if (level <= 0.0001f) x[i] *= 10000.0f * level;
    }
  }
  static void render(State* s) {
    const float* p = s->p; const int shape = kit::option(p[P_CARRIER], 6);
    const float wet = 1.0f - WarpsCore::vocoding(p[P_ALGO]);
    float mod[BLOCK], car[BLOCK];
    if (shape == 5) for (int i = 0; i < BLOCK; i++) { car[i] = 1.4f * s->inL[i]; mod[i] = 1.4f * s->inR[i]; }
    else {
      for (int i = 0; i < BLOCK; i++) mod[i] = s->inL[i] + s->inR[i];
      s->osc.render(shape, p[P_FREQ] / s->rate, nullptr, car, BLOCK);
    }
    if (shape == 5) hush(s->gate[0], car);
    hush(s->gate[1], mod);
    s->core.amplify(0, p[P_LEVEL1], wet, car); s->core.amplify(1, p[P_LEVEL2], wet, mod);
    s->core.run(mod, car, s->ready, p[P_ALGO], p[P_TIMBRE]);
    for (int i = 0; i < BLOCK; i++) s->ready[i] *= 0.7f;
  }
};
