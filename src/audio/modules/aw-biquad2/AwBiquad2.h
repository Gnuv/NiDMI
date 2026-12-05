#pragma once
/* BIQUAD2 (MESURES §426) — Airwindows' Biquad2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Biquad2: Biquad with its settings chased smoothly (the frequency slowly, faster upward), a sine before and an
 * arcsine after, and for low corners an average of up to ten taps after the filter; « Inv/Mélange » bipolar.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwBiquad2 {
  enum { P_TYPE, P_FREQ, P_Q, P_OUTPUT, P_INV_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float fc, rc, oc, wc; float m[2][4]; float b[2][10]; bool init;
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
    const float type = s->p[P_TYPE]; (void)type;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float q = s->p[P_Q]; (void)q;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float inv_wet = s->p[P_INV_WET]; (void)inv_wet;
    const int t = (int)lrintf(type) + 1;
    float average = freq * freq;
    float ftarget = (average * 0.39f) / overallscale;
    if (ftarget < 0.0015f / overallscale) ftarget = 0.0015f / overallscale;
    float rtarget = (q * q * 49.99f) + 0.01f; if (rtarget < 1.0f) rtarget = 1.0f;
    float otarget = output; if (t < 3) otarget /= sqrtf(rtarget);
    const float wtarget = (inv_wet * 2.0f) - 1.0f;
    average = (1.0f - average) * 10.0f;
    if (t == 1 || t == 3) average = 1.0f;
    float fw[10]; float gain = average;
    for (int i = 0; i < 10; i++) { if (gain > 1.0f) { fw[i] = 1.0f; gain -= 1.0f; } else { fw[i] = gain; gain = 0.0f; } }
    if (average < 1.0f) average = 1.0f;
    for (int i = 0; i < 10; i++) fw[i] /= average;
    if (!z.init) { z.fc = 0.0015f; z.rc = 0.001f; z.oc = 1.0f; z.wc = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float cs = z.fc < ftarget ? 500000.0f : 50000.0f;
      cs /= z.rc; cs *= overallscale;
      z.fc = ((z.fc * cs) + ftarget) / (cs + 1.0f);
      const float fast = 1000.0f * overallscale;
      z.rc = ((z.rc * fast) + rtarget) / (fast + 1.0f);
      z.oc = ((z.oc * fast) + otarget) / (fast + 1.0f);
      z.wc = ((z.wc * fast) + wtarget) / (fast + 1.0f);
      float fcc = z.fc; if (fcc > 0.49f) fcc = 0.49f;
      const float K = tanf(3.14159265f * fcc), norm = 1.0f / (1.0f + K / z.rc + K * K);
      float k0, k1, k2, k3;
      if (t == 1) { k0 = K * K * norm; k1 = 2.0f * k0; k2 = k0; k3 = 2.0f * (K * K - 1.0f) * norm; }
      else if (t == 2) { k0 = norm; k1 = -2.0f * k0; k2 = k0; k3 = 2.0f * (K * K - 1.0f) * norm; }
      else if (t == 3) { k0 = K / z.rc * norm; k1 = 0.0f; k2 = -k0; k3 = 2.0f * (K * K - 1.0f) * norm; }
      else { k0 = (1.0f + K * K) * norm; k1 = 2.0f * (K * K - 1.0f) * norm; k2 = k0; k3 = k1; }
      const float k4 = (1.0f - K / z.rc + K * K) * norm;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = sinf(io[c]);
        float* m = z.m[c];
        const float o = k0 * v + k1 * m[0] + k2 * m[1] - k3 * m[2] - k4 * m[3];
        m[1] = m[0]; m[0] = v; m[3] = m[2]; m[2] = o;
        v = o;
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        float* bb = z.b[c];
        for (int i = 9; i > 0; i--) bb[i] = bb[i - 1];
        bb[0] = v;
        v *= fw[0];
        for (int i = 1; i < 10; i++) v += bb[i] * fw[i];
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        v = asinf(v);
        if (z.oc < 1.0f) v *= z.oc;
        if (z.wc < 1.0f) v = (v * z.wc) + (dry * (1.0f - fabsf(z.wc)));
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
