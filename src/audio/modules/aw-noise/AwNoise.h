#pragma once
/* NOISE (MESURES §426) — Airwindows' Noise (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Noise: a noise that follows the input — its level opens a lowpass (HighCut) that a surge holds and lets
 * fall (Decay); a pseudo-random centring force shapes its lows (LowCut, LShape), Distance softens it.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwNoise {
  enum { P_HIGH_CUT, P_LOW_CUT, P_L_SHAPE, P_DECAY, P_DISTANCE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float nA[2], nB[2], nC[2], rA[2], rB[2], surge[2]; float b[2][10]; uint32_t fpd[2]; int position, quadratic; bool flip[2], filterflip;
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
    z.position = 99999999; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline int32_t nseSq(int32_t x) { return (int32_t)((uint32_t)x * (uint32_t)x); }  // upstream's int wraps
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float high_cut = s->p[P_HIGH_CUT]; (void)high_cut;
    const float low_cut = s->p[P_LOW_CUT]; (void)low_cut;
    const float l_shape = s->p[P_L_SHAPE]; (void)l_shape;
    const float decay = s->p[P_DECAY]; (void)decay;
    const float distance = s->p[P_DISTANCE]; (void)distance;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    static const int16_t DCUT[38] = {3, 3, 5, 7, 11, 13, 17, 19, 23, 27, 31, 53, 71, 113, 131, 173, 191, 233, 293, 311,
      373, 419, 431, 479, 541, 593, 613, 673, 719, 733, 797, 839, 907, 971, 1013, 1031, 1087, 1091};
    const float target = high_cut * 3.5f;
    const float rumble = target * 0.005f;
    int lc = (int)floorf(l_shape * 38.0f);
    const int dcut = lc > 37 ? 1151 : DCUT[lc < 0 ? 0 : lc];
    const int lowcut = (int)floorf(low_cut * 22.0f) + 1;
    float decayK = 0.001f - ((1.0f - powf(1.0f - decay, 3.0f)) * 0.001f);
    if (decayK == 0.001f) decayK = 0.1f;
    const float wet = dry_wet * 0.01f;
    float scale = (distance * 9.0f) + 1.0f;
    float g = scale, fk[10];
    for (int k = 0; k < 10; k++) { if (g > 1.0f) { fk[k] = 1.0f; g -= 1.0f; } else { fk[k] = g; g = 0.0f; } }
    for (int k = 0; k < 10; k++) fk[k] /= scale;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      float co[2], inv[2];
      for (int c = 0; c < 2; c++) {
        const float a = fabsf(io[c]);
        const float rn = (float)z.fpd[c] / 4294967295.0f;
        if (z.surge[c] < a) { z.surge[c] += rn * (a - z.surge[c]); if (z.surge[c] > 1.0f) z.surge[c] = 1.0f; }
        else { z.surge[c] -= rn * (z.surge[c] - a) * decayK; if (z.surge[c] < 0.0f) z.surge[c] = 0.0f; }
        const float t = target * z.surge[c];
        co[c] = t * t * t * t * t; if (co[c] > 1.0f) co[c] = 1.0f;
        inv[c] = 1.0f - co[c];
        z.flip[c] = !z.flip[c];
      }
      z.filterflip = !z.filterflip;
      z.quadratic -= 1;
      if (z.quadratic < 0) {
        z.position += 1;
        int32_t q = nseSq(z.position) % 170003;
        q = nseSq(q) % 17011;
        q = nseSq(q) % dcut;
        q = nseSq(q) % lowcut;
        z.quadratic = q;
        for (int c = 0; c < 2; c++) z.flip[c] = z.nA[c] < 0.0f;
      }
      for (int c = 0; c < 2; c++) {
        uint32_t& fp = z.fpd[c];
        fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
        const float rn = (float)fp / 4294967295.0f;
        if (z.flip[c]) z.nA[c] += rn; else z.nA[c] -= rn;
        float v;
        if (z.filterflip) { z.nB[c] = (z.nB[c] * inv[c]) + (z.nA[c] * co[c]); v = z.nB[c] + z.nC[c]; z.rA[c] = (z.rA[c] * (1.0f - rumble)) + (v * rumble); }
        else { z.nC[c] = (z.nC[c] * inv[c]) + (z.nA[c] * co[c]); v = z.nB[c] + z.nC[c]; z.rB[c] = (z.rB[c] * (1.0f - rumble)) + (v * rumble); }
        v -= (z.rA[c] + z.rB[c]);
        v *= (1.0f - rumble);
        v = (v * wet) + (io[c] * (1.0f - wet));
        float* B = z.b[c];
        for (int k = 9; k > 0; k--) B[k] = B[k - 1];
        B[0] = v;
        float acc = 0.0f;
        for (int k = 0; k < 10; k++) acc += B[k] * fk[k];
        io[c] = acc;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
