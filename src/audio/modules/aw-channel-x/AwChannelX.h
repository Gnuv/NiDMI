#pragma once
/* CHANNELX (MESURES §426) — Airwindows' ChannelX (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ChannelX: a console channel — a dielectric-scaled one-pole « Purest Console » soft clip (two filters taking
 * turns), Spiral (sin of x·|x|) fading into Density (sin) as Drive rises, derivative anti-aliasing (BIP) after
 * each clip, and a golden-ratio slew clamp whose threshold and amount change with the console type.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChannelX {
  enum { P_TYPE, P_DRIVE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float rbA[2], rbB[2]; float last[2][3]; float drb[2][4], pra[2][4], prb[2][4], dv[2][4], pv[2][4]; bool flip;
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
  static inline float chxBip(float* d, float* p, float delta, float v) {
    d[0] = delta - v;
    d[1] = p[0] - d[0]; p[0] = d[0];
    d[2] = p[1] - d[1]; p[1] = d[1];
    d[3] = p[2] - d[2]; p[2] = d[2];
    const float e = p[3] - d[3]; p[3] = d[3];
    return v * (1.0f + (fabsf(d[2]) * 0.0618f) + (fabsf(d[3]) * -0.05982f) + (fabsf(e) * 0.0206f));
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float type = s->p[P_TYPE]; (void)type;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float output = s->p[P_OUTPUT]; (void)output;
    float density = drive * 2.0f;
    float phattity = density - 1.0f;
    if (density > 1.0f) density = 1.0f;
    if (phattity < 0.0f) phattity = 0.0f;
    const float nonLin = 5.0f - density;
    static const float RB[5] = {0.005832f, 0.004096f, 0.004913f, 0.009216f, 0.011449f};
    static const float TH[5] = {0.33362176f, 0.59969536f, 0.84934656f, 0.149f, 0.092f};
    int t = (int)(type + 0.5f); if (t < 0) t = 0; if (t > 4) t = 4;
    const float rbAmount = RB[t] / overallscale, threshold = TH[t];
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float ds = fabsf(2.0f - ((v + nonLin) / nonLin));
        float& rb = z.flip ? z.rbA[c] : z.rbB[c];
        rb = (rb * (1.0f - (rbAmount * ds))) + (v * rbAmount * ds);
        if (fabsf(rb) > 1.0e-20f) {
          const float delta = v;
          float x = v * rb * 0.96f;
          x = ((x * x) * -0.166666666666666f) * (x * x) + x;
          v = x / (rb * 0.96f);
          v = chxBip(z.drb[c], z.flip ? z.pra[c] : z.prb[c], delta, v);
        }
        v -= rb * 0.92f;
        const float delta = v, dry = v;
        v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        const float phat = sinf(v * 1.57079633f);
        v *= 1.2533141373155f;
        float dist = sinf(v * fabsf(v));
        dist /= (fabsf(v) == 0.0f ? 1.0f : fabsf(v));
        v = dist;
        if (density < 1.0f) v = (dry * (1.0f - density)) + (dist * density);
        if (phattity > 0.0f) v = (v * (1.0f - phattity)) + (phat * phattity);
        v = chxBip(z.dv[c], z.pv[c], delta, v);
        float* ls = z.last[c];
        float clamp = (ls[1] - ls[2]) * 0.381966011250105f;
        clamp -= (ls[0] - ls[1]) * 0.6180339887498948f;
        clamp += v - ls[0];
        ls[2] = ls[1]; ls[1] = ls[0]; ls[0] = v;
        if (clamp > threshold) v = ls[1] + threshold;
        if (-clamp > threshold) v = ls[1] - threshold;
        ls[0] = (ls[0] * 0.381966011250105f) + (v * 0.6180339887498948f);
        io[c] = output < 1.0f ? v * output : v;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
