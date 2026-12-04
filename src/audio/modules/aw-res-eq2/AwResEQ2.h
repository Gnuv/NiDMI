#pragma once
/* RESEQ2 (MESURES §426) — Airwindows' ResEQ2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ResEQ2: a mid boost made by a short FIR of up to 64 resonant taps, swept in frequency, its boost
 * deepening the resonance.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwResEQ2 {
  enum { P_M_SWEEP, P_M_BOOST, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float mpk[2][2005]; float f[66]; float pf, pa; int mpc;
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
    z.pf = z.pa = -1.0f; z.mpc = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float m_sweep = s->p[P_M_SWEEP]; (void)m_sweep;
    const float m_boost = s->p[P_M_BOOST]; (void)m_boost;
    int ce = (int)floorf(overallscale); if (ce < 1) ce = 1; if (ce > 4) ce = 4;
    const float fq = powf(m_sweep + 0.15f, 3.0f), am = m_boost * m_boost;
    const int mx = (int)(am * 63.0f) + 1;
    if (fq != z.pf || am != z.pa) {
      for (int x = 0; x < mx; x++) {
        const float env = sinf(((float)(mx - x) / (float)mx) * 1.570796327f);
        z.f[x] = ((float)x * fq < 0.785398163f) ? sinf(((float)x * fq) * 4.0f) * fq * env : cosf((float)x * fq) * fq * env;
      }
      z.pf = fq; z.pa = am;
    }
    const float wgt = ce == 1 ? 1.0f : (ce == 2 ? 0.5f : (ce == 3 ? 0.333f : 0.25f));
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.mpc++; if (z.mpc < 1 || z.mpc > 2001) z.mpc = 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float* m = z.mpk[c]; m[z.mpc] = io[c];
        float acc = 0.0f;
        for (int x = 0; x < mx; x++) {
          int y = x * ce;
          for (int j = 0; j < ce; j++, y--) { const int i = z.mpc - y; acc += m[i + (i < 1 ? 2001 : 0)] * z.f[x] * wgt; }
        }
        io[c] = (acc * am) + ((1.5f - am > 1.0f) ? io[c] : io[c] * (1.5f - am));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
