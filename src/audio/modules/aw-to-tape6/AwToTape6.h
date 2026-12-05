#pragma once
/* TOTAPE6 (MESURES §426) — Airwindows' ToTape6 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ToTape6: input in dB, flutter, a softened high roll-off, a head bump through a wide bandpass in the sine
 * domain, the tape body the same way, Mojo saturation, the flutter's own difference added back (UnBox), and ADClip.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwToTape6 {
  enum { P_INPUT, P_SOFTEN, P_HEAD_B, P_FLUTTER, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][502]; float roll[2][2], bump[2][2]; float sb[2][2][2], si[2][2][2]; float last[2];
    int gcount; float rateof, sweep, nextmax; bool flip; uint32_t fpd[2];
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
    z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u; z.rateof = 0.5f; z.sweep = 3.14159265f; z.nextmax = 0.5f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline void tt6Coef(float* q, float f, float res) {
    const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / res + K * K);
    q[0] = K / res * norm; q[1] = -q[0];
    q[2] = 2.0f * (K * K - 1.0f) * norm; q[3] = (1.0f - K / res + K * K) * norm;
  }
  static inline float tt6Bq(const float* q, float* s, float x) {   // bandpass, its middle term zero
    const float o = (x * q[0]) + s[0];
    s[0] = -(o * q[2]) + s[1];
    s[1] = (x * q[1]) - (o * q[3]);
    return o;
  }
  static inline float tt6Asin(float x) { x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x); return asinf(x); }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float soften = s->p[P_SOFTEN]; (void)soften;
    const float head_b = s->p[P_HEAD_B]; (void)head_b;
    const float flutter = s->p[P_FLUTTER]; (void)flutter;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float inputgain = powf(10.0f, ((input - 0.5f) * 24.0f) / 20.0f);
    const float soft = soften * soften;
    const float roll = (1.0f - (soft * 0.45f)) / overallscale;
    const float hbCtl = head_b * 0.25f * inputgain;
    const float hbFreq = 0.12f / overallscale;
    float qB[4], qT[4];
    tt6Coef(qB, 0.007f / overallscale, 0.0009f);
    tt6Coef(qT, 0.032f / overallscale, 0.0007f);
    const float dep = flutter * flutter * overallscale * 70.0f;
    const float fluttertrim = (0.0024f * flutter * flutter) / overallscale;
    const float outputgain = powf(10.0f, ((output - 0.5f) * 24.0f) / 20.0f);
    const float refclip = 0.99f, softness = 0.618033988749894848f;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.sb[c][k][j]) < 1e-30f) z.sb[c][k][j] = 0.0f;
      if (fabsf(z.si[c][k][j]) < 1e-30f) z.si[c][k][j] = 0.0f;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      const float dry[2] = {l, r};
      if (inputgain < 1.0f) { io[0] *= inputgain; io[1] *= inputgain; }
      const float flr = (float)z.fpd[0] / 4294967295.0f;
      if (z.gcount < 0 || z.gcount > 499) z.gcount = 499;
      z.d[0][z.gcount] = io[0]; z.d[1][z.gcount] = io[1];
      int count = z.gcount;
      if (dep != 0.0f) {
        const float offset = dep + (dep * z.rateof * z.rateof * sinf(z.sweep));
        count += (int)floorf(offset);
        const float fr = offset - floorf(offset);
        for (int c = 0; c < 2; c++) {
          const float* D = z.d[c];
          io[c] = (D[count - ((count > 499) ? 500 : 0)] * (1.0f - fr)) + (D[count + 1 - ((count + 1 > 499) ? 500 : 0)] * fr);
        }
        z.rateof = (z.rateof * (1.0f - fluttertrim)) + (z.nextmax * fluttertrim);
        z.sweep += z.rateof * fluttertrim;
        if (z.sweep >= 6.28318531f) { z.sweep -= 3.14159265f; z.nextmax = 0.24f + (flr * 0.74f); }
      }
      z.gcount--;
      const int a = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        const float vib = io[c];
        float v = vib;
        float& R = z.roll[c][a];
        R = (R * (1.0f - roll)) + (v * roll);
        const float highs = v - R;
        float& H = z.bump[c][a];
        H += v * 0.05f;
        H -= H * H * H * hbFreq;
        H = tt6Asin(tt6Bq(qB, z.sb[c][a], sinf(H)));
        v = tt6Asin(tt6Bq(qT, z.si[c][a], sinf(v)));
        const float ground = vib - v;
        if (inputgain > 1.0f) v *= inputgain;
        float sf = fabsf(highs) * 1.57079633f; if (sf > 1.57079633f) sf = 1.57079633f;
        sf = 1.0f - cosf(sf);
        if (highs > 0.0f) v -= sf; else if (highs < 0.0f) v += sf;
        const float sup = (1.0f - fabsf(v)) * 0.00013f;
        for (int k = 0; k < 2; k++) {
          float& B = z.bump[c][k];
          if (B > sup) B -= sup;
          if (B < -sup) B += sup;
        }
        v += (z.bump[c][0] + z.bump[c][1]) * hbCtl;
        v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        const float mojo = powf(fabsf(v), 0.25f);
        if (mojo > 0.0f) v = sinf(v * mojo * 1.57079633f) / mojo;
        v += ground;
        v *= outputgain;
        float& L = z.last[c];
        if (L >= refclip) L = (v < refclip) ? (refclip * softness) + (v * (1.0f - softness)) : refclip;
        if (L <= -refclip) L = (v > -refclip) ? (-refclip * softness) + (v * (1.0f - softness)) : -refclip;
        if (v > refclip) v = (L < refclip) ? (refclip * softness) + (L * (1.0f - softness)) : refclip;
        if (v < -refclip) v = (L > -refclip) ? (-refclip * softness) + (L * (1.0f - softness)) : -refclip;
        L = v;
        v = v > refclip ? refclip : (v < -refclip ? -refclip : v);
        io[c] = (v * dry_wet) + (dry[c] * (1.0f - dry_wet));
        uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
