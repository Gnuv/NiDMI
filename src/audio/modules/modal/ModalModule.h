/**
 * ModalModule.h — the resonator bench of the prism of sound, by hand (PROPOSITION_PRISME §12 step 1,
 * MESURES §438).
 *
 * The same sound as the Faust modal-8 … modal-64 (a bank of coupled-form resonators struck by a click), the
 * number of modes a setting (8 to 64), written for the card's core: the Faust code keeps every state in the
 * voice's PSRAM, written and shifted each sample, and recomputes sin/cos/exp/pow of every mode each block —
 * ~100 cycles a mode and a sample, measured. Here a mode's state lives in registers for the whole block (one
 * load and one store a block), four modes share a pass over the output, and the coefficients are computed only
 * when a note or a setting changes them.
 *
 * Mode i (from 0): frequency freq × (i + 1) × (1 + inharm × i), level 1 / (i + 1)^tilt, decay time
 * decay / (1 + damp × i); a mode above 0.45 × the sample rate is silent. A new gate strikes (adds its level
 * × gain to each mode); let go, the voice falls in Release.
 */
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <new>
#include "../Module.h"

struct ModalModule {
  enum { MAX = 64 };
  enum { P_MODES, P_DECAY, P_INHARM, P_DAMP, P_TILT, P_RELEASE, P_LEVEL, P_COUNT };

  struct State {
    float s[MAX], q[MAX];          // the modes' phasors
    float rc[MAX], rs[MAX];        // r cos w, r sin w
    float amp[MAX];                // a strike's level, mode by mode
    float p[P_COUNT];
    float sr, freq, gain, env, relMul;
    int   n;                       // modes sounding (a multiple of 4)
    uint8_t gate, strike, dirty;
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module&) {
    State* x = new (mem) State();
    memset(x, 0, sizeof(State));
    x->sr = float(sampleRate);
    x->freq = 220.0f;
    const float def[P_COUNT] = {16, 2, 0.02f, 0.3f, 0.8f, 0.3f, 0.7f};
    for (int i = 0; i < P_COUNT; i++) x->p[i] = def[i];
    x->dirty = 1;
    return x;
  }

  static void clear(void* h) {
    State* x = static_cast<State*>(h);
    memset(x->s, 0, sizeof x->s); memset(x->q, 0, sizeof x->q);
    x->env = 0; x->gate = 0; x->strike = 0;
  }

  static void set(void* h, uint8_t i, float v) {
    State* x = static_cast<State*>(h);
    if (i < P_COUNT && x->p[i] != v) { x->p[i] = v; x->dirty = 1; }
  }

  static void note(void* h, float freq, float gate, float gain) {
    State* x = static_cast<State*>(h);
    if (freq != x->freq) { x->freq = freq; x->dirty = 1; }
    const uint8_t g = gate > 0.0f;
    if (g && !x->gate) { x->strike = 1; x->gain = gain; }
    x->gate = g;
  }

  static void coefficients(State* x) {
    int n = int(x->p[P_MODES] + 0.5f);
    n = n < 4 ? 4 : n > MAX ? MAX : n;
    x->n = (n + 3) & ~3;
    const float nyq = 0.45f * x->sr;
    float sum = 0.0f;
    for (int i = 0; i < x->n; i++) {
      const float f = x->freq * float(i + 1) * (1.0f + x->p[P_INHARM] * float(i));
      const float t = x->p[P_DECAY] / (1.0f + x->p[P_DAMP] * float(i));
      const float r = expf(-6.9077553f / (t * x->sr));
      const float w = 6.2831853f * (f < nyq ? f : nyq) / x->sr;
      x->rc[i] = r * cosf(w);
      x->rs[i] = r * sinf(w);
      x->amp[i] = f < nyq ? powf(float(i + 1), -x->p[P_TILT]) : 0.0f;
      sum += x->amp[i];
    }
    /* Every mode starts at its level at the strike, in phase: the sum is the peak. Normalised INTO the strike, the
     * level does not jump with the count of modes or the tilt (64 modes at tilt 0 peaked at 32 x level, 5 on the
     * bench) — and a setting changed while the modes ring does not rescale them (normalised at the output, a tilt
     * moved from 0 to 3 multiplied the ringing by 50). */
    const float norm = sum > 0.0f ? 1.0f / sum : 0.0f;
    for (int i = 0; i < x->n; i++) x->amp[i] *= norm;
    x->relMul = expf(-6.9077553f / (x->p[P_RELEASE] * x->sr));
    x->dirty = 0;
  }

  static void compute(void* h, int frames, float**, float** out) {
    State* x = static_cast<State*>(h);
    if (x->dirty) coefficients(x);
    if (x->strike) {
      /* the mallet touches what still rings and halves it, then adds its strike: strikes in a row stay under twice
       * the level (added in full, a roll on a long decay piled up to 4 x on the bench) */
      for (int i = 0; i < x->n; i++) {
        x->s[i] = 0.5f * x->s[i] + x->amp[i] * x->gain;
        x->q[i] *= 0.5f;
      }
      x->strike = 0;
      x->env = 1.0f;
    }
    float* o = out[0];
    memset(o, 0, sizeof(float) * frames);
    for (int i = 0; i < x->n; i += 4) {
      float s0 = x->s[i], s1 = x->s[i + 1], s2 = x->s[i + 2], s3 = x->s[i + 3];
      float q0 = x->q[i], q1 = x->q[i + 1], q2 = x->q[i + 2], q3 = x->q[i + 3];
      const float c0 = x->rc[i], c1 = x->rc[i + 1], c2 = x->rc[i + 2], c3 = x->rc[i + 3];
      const float k0 = x->rs[i], k1 = x->rs[i + 1], k2 = x->rs[i + 2], k3 = x->rs[i + 3];
      for (int n = 0; n < frames; n++) {
        float t;
        t = c0 * s0 - k0 * q0; q0 = k0 * s0 + c0 * q0; s0 = t;
        t = c1 * s1 - k1 * q1; q1 = k1 * s1 + c1 * q1; s1 = t;
        t = c2 * s2 - k2 * q2; q2 = k2 * s2 + c2 * q2; s2 = t;
        t = c3 * s3 - k3 * q3; q3 = k3 * s3 + c3 * q3; s3 = t;
        o[n] += (s0 + s1) + (s2 + s3);
      }
      // a mode under -200 dB is zero: no denormals for the rest of its life
      if (fabsf(s0) + fabsf(q0) < 1e-10f) s0 = q0 = 0; if (fabsf(s1) + fabsf(q1) < 1e-10f) s1 = q1 = 0;
      if (fabsf(s2) + fabsf(q2) < 1e-10f) s2 = q2 = 0; if (fabsf(s3) + fabsf(q3) < 1e-10f) s3 = q3 = 0;
      x->s[i] = s0; x->s[i + 1] = s1; x->s[i + 2] = s2; x->s[i + 3] = s3;
      x->q[i] = q0; x->q[i + 1] = q1; x->q[i + 2] = q2; x->q[i + 3] = q3;
    }
    // the release, then the level
    float env = x->env;
    const float mul = x->gate ? 1.0f : x->relMul;
    const float lv = x->p[P_LEVEL];
    for (int n = 0; n < frames; n++) { env *= mul; o[n] *= env * lv; }
    x->env = env < 1e-6f ? 0.0f : env;
    if (x->env == 0.0f) { memset(x->s, 0, sizeof(float) * x->n); memset(x->q, 0, sizeof(float) * x->n); }
  }
};
