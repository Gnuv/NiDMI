/**
 * PrismModule.h — an object of the prism of sound as an instrument of the card (PROPOSITION_PRISME §12 step 3,
 * MESURES §446): one voice of the DSP core (prism.c) and the object's model, compiled INTO the external.
 *
 * An external calls nothing but Imports.cpp — no file: the model travels in the image (prism_model.gen.h, MODEL[]),
 * one external per object (scripts/prisme/external.py writes its folder: this file, prism.{h,c}, the model, its
 * module.json). The card loads it as any external — from storage, or from the SD's reserve (/externals). Every voice
 * of every block shares the model, read-only, and one picker.
 *
 * A note: velocity → layer, `place` (0-1, a CC) → place on the object; a variant drawn among the cell's, never the
 * same twice in a row; its first `modes` modes ring, transposed from the model's key center by `keytrack`.
 * `ring` (Résonance) multiplies every mode's decay (0.1 to 10, the ringing modes too: a dry knock made to ring as it never
 * did). Let go, the object rings on, unless `damp` (0-1) muffles it — a hand on it: 0 nothing, 0.5 gone in ~0.3 s,
 * 1 in 30 ms (MESURES §447: in seconds from 0 to 5, most of its travel was too slow to hear).
 */
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <new>
#include "../Module.h"

#include "prism.c"
#include "prism_model.gen.h"     // PRISM_MODEL[], PRISM_MODEL_BYTES, PRISM_KEY_CENTER

struct PrismModule {
  enum { P_PLACE, P_MODES, P_KEYTRACK, P_RING, P_DAMP, P_VELTRACK, P_LEVEL, P_COUNT };

  struct State {
    prism_voice v;
    float p[P_COUNT];
    float sr, freq, vel;
    uint8_t gate, strike, release;
  };

  /* the model, opened by the first create (a writer's task, never the audio's) */
  static prism_model& model() { static prism_model m; return m; }
  static prism_picker& picker() { static prism_picker p; return p; }
  static uint8_t& opened() { static uint8_t o; return o; }

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module&) {
    if (!opened()) {
      if (prism_open(&model(), PRISM_MODEL, PRISM_MODEL_BYTES, nullptr, 0) != 0) return nullptr;
      prism_picker_init(&picker(), 0x5eed1234u);
      opened() = 1;
    }
    State* x = new (mem) State();
    memset(x, 0, sizeof(State));
    prism_voice_init(&x->v);
    x->sr = float(sampleRate);
    x->freq = 261.6256f;
    const float def[P_COUNT] = {0.5f, 16, 1, 1, 0, 0.3f, 1};
    for (int i = 0; i < P_COUNT; i++) x->p[i] = def[i];
    return x;
  }

  static void clear(void* h) {
    State* x = static_cast<State*>(h);
    prism_voice_init(&x->v);
    x->gate = x->strike = x->release = 0;
  }

  static void set(void* h, uint8_t i, float v) {
    State* x = static_cast<State*>(h);
    if (i < P_COUNT) x->p[i] = v;
  }

  /* may come from another task than compute: it only leaves word for compute */
  static void note(void* h, float freq, float gate, float gain) {
    State* x = static_cast<State*>(h);
    const uint8_t g = gate > 0.0f;
    if (g && !x->gate) { x->freq = freq; x->vel = gain; x->strike = 1; }
    if (!g && x->gate) x->release = 1;
    x->gate = g;
  }

  static void compute(void* h, int frames, float**, float** out) {
    State* x = static_cast<State*>(h);
    prism_voice_decay(&x->v, x->p[P_RING]);       // a change only: one expf a ringing mode
    if (x->strike) {
      x->strike = 0;
      const prism_model& m = model();
      const int i = prism_pick(&m, &picker(), x->vel, x->p[P_PLACE]);
      const float semis = 12.0f * log2f(x->freq / (440.0f * exp2f((PRISM_KEY_CENTER - 69) / 12.0f)));
      const float vt = x->p[P_VELTRACK];
      prism_voice_strike(&x->v, &m, i, int(x->p[P_MODES] + 0.5f), x->p[P_LEVEL] * (1.0f - vt + vt * x->vel),
                         semis * x->p[P_KEYTRACK], x->sr);
    }
    if (x->release) {
      x->release = 0;
      const float a = x->p[P_DAMP];
      if (a > 0.0f) prism_voice_release(&x->v, 3.0f * powf(0.01f, a), x->sr);   // 3 s at the least, 30 ms at 1
    }
    memset(out[0], 0, sizeof(float) * frames);
    prism_voice_render(&x->v, out[0], frames);
  }
};
