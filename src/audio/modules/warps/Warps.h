#pragma once
/* WARPS — two oscillators that change one another: Warps' dial of cross-modulations, then its vocoder. The module had one
 * oscillator and waited for a second sound; here the second is a second oscillator, at an interval of the first. */
#include "WarpsCore.h"

struct Warps {
  enum { P_ALGO, P_TIMBRE, P_CARRIER, P_LEVEL1, P_TUNE, P_MODULATOR, P_INTERVAL, P_FINE, P_LEVEL2, P_FM, P_ENV_DECAY, P_ENV_TIMBRE, P_ENV_LEVEL, P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE, P_VELOCITY, P_BEND, P_BENDRANGE, P_COUNT };
  static constexpr int BLOCK = WarpsCore::BLOCK;
  struct State {
    WarpsCore core;
    WarpsOsc osc[2];
    kit::Adsr amp;
    float p[P_COUNT], rate, inv, hz, level, env;
    float ready[BLOCK];
    int left; bool dirty;
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = new (mem) State;
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->inv = 1.0f / s->rate;
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    s->core.clear(s->rate); s->osc[0].clear(11); s->osc[1].clear(23); s->amp.clear();
    s->hz = 220.0f; s->level = 0.8f; s->env = 0.0f; s->left = 0; s->dirty = true;
    memset(s->ready, 0, sizeof s->ready);
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) { State* s = static_cast<State*>(h); s->p[i] = v; if (i >= P_ATTACK && i <= P_RELEASE) s->dirty = true; } }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->amp.gate(false); return; }
    s->hz = freq; s->level = 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY];
    s->env = 1.0f; s->amp.gate(true);
  }
  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    float* o = out[0];
    if (s->dirty) { s->dirty = false; s->amp.set(s->p[P_ATTACK], s->p[P_DECAY], s->p[P_SUSTAIN], s->p[P_RELEASE], s->rate); }
    if (s->amp.idle()) { memset(o, 0, sizeof(float) * (size_t)frames); s->left = 0; return; }
    for (int i = 0; i < frames; i++) {
      if (!s->left) { render(s); s->left = BLOCK; }
      o[i] = 0.5f * s->level * s->amp.next() * s->ready[BLOCK - s->left--];
    }
  }
  static void render(State* s) {
    const float* p = s->p;
    s->env *= kit::exp2(-10.0f * (float)BLOCK / (s->rate * p[P_ENV_DECAY]));
    const float hz = s->hz * kit::semitones(p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE]);
    const float wet = 1.0f - WarpsCore::vocoding(p[P_ALGO]);
    float mod[BLOCK], car[BLOCK], push[BLOCK];
    s->osc[1].render(kit::option(p[P_MODULATOR], 5), hz * kit::semitones(p[P_INTERVAL] + 0.01f * p[P_FINE]) * s->inv, nullptr, mod, BLOCK);
    const float fm = p[P_FM] * p[P_FM];
    for (int i = 0; i < BLOCK; i++) push[i] = fm * mod[i];
    s->osc[0].render(kit::option(p[P_CARRIER], 5), hz * s->inv, fm > 0.0f ? push : nullptr, car, BLOCK);
    s->core.amplify(0, p[P_LEVEL1], wet, car);
    s->core.amplify(1, kit::unit(p[P_LEVEL2] + p[P_ENV_LEVEL] * (s->env - (p[P_ENV_LEVEL] > 0.0f ? 0.0f : 1.0f)) * (p[P_ENV_LEVEL] > 0.0f ? 1.0f : -1.0f)), wet, mod);
    /* The dial's last tenth freezes the vocoder's bands: a voice that has not spoken yet would freeze silence. */
    s->core.run(mod, car, s->ready, p[P_ALGO] < 7.9f ? p[P_ALGO] : 7.9f, kit::unit(p[P_TIMBRE] + p[P_ENV_TIMBRE] * s->env));
  }
};
