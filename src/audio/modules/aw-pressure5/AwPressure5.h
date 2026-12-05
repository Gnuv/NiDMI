#pragma once
/* PRESSURE5 (MESURES §426) — Airwindows' Pressure5 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Pressure5: Pressure4's linked « mu » compressor, its mu curve now steered by the slew of the output (« Patte/Griffe »
 * pushes it either way), up to 4× output gain and ClipOnly2 at the end; above 48 kHz fixed lowpasses at 24 kHz.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPressure5 {
  enum { P_PRESSURE, P_SPEED, P_MU, P_PAWCLAW, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float k[5]; float ma[2][2], mb[2][2]; float muSpeed[2], muCoef[2]; float slewMax; float last[2], inter[2][17]; bool wp[2], wn[2]; bool flip, init;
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
  static inline float fmx(float a, float b) { return a > b ? a : b; }
  static inline float fmn(float a, float b) { return a < b ? a : b; }
  // ClipOnly2, one channel: a clipper that only acts on the samples that clip, with the latency of one 44.1 kHz sample.
  static inline float clipOnly2(float v, float& last, float* inter, bool& pos, bool& neg, int spacing) {
    if (v > 4.0f) v = 4.0f; if (v < -4.0f) v = -4.0f;
    if (pos) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
    pos = false;
    if (v > 0.9549925859f) { pos = true; v = 0.7058208f + (last * 0.2609148f); }
    if (neg) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
    neg = false;
    if (v < -0.9549925859f) { neg = true; v = -0.7058208f + (last * 0.2609148f); }
    inter[spacing] = v;
    v = last;
    for (int x = spacing; x > 0; x--) inter[x - 1] = inter[x];
    last = inter[0];
    return v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float pressure = s->p[P_PRESSURE]; (void)pressure;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float mu = s->p[P_MU]; (void)mu;
    const float pawclaw = s->p[P_PAWCLAW]; (void)pawclaw;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float threshold = 1.0f - (pressure * 0.95f);
    const float makeup = 1.0f / threshold;
    float release = powf(1.28f - speed, 5.0f) * 32768.0f;
    const float fastest = sqrtf(release) / overallscale;
    release /= overallscale;
    const float paws = -(pawclaw - 0.5f) * 1.618033988749894f;
    const float outputGain = (output * 2.0f) * (output * 2.0f);
    const float ff = 24000.0f / s->rate;
    const bool fix = ff < 0.4999f;
    if (fix) {
      const float K = tanf(3.14159265f * ff), norm = 1.0f / (1.0f + K / 0.7071f + K * K);
      z.k[0] = K * K * norm; z.k[1] = 2.0f * z.k[0]; z.k[2] = z.k[0]; z.k[3] = 2.0f * (K * K - 1.0f) * norm; z.k[4] = (1.0f - K / 0.7071f + K * K) * norm;
    }
    if (!z.init) { z.muSpeed[0] = z.muSpeed[1] = 10000.0f; z.muCoef[0] = z.muCoef[1] = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float dry0 = l, dry1 = r;
      float io[2] = {l * makeup, r * makeup};
      if (fix) for (int c = 0; c < 2; c++) {
        const float t = (io[c] * z.k[0]) + z.ma[c][0];
        z.ma[c][0] = (io[c] * z.k[1]) - (t * z.k[3]) + z.ma[c][1];
        z.ma[c][1] = (io[c] * z.k[2]) - (t * z.k[4]);
        io[c] = t;
      }
      float sense = fabsf(io[0]); if (fabsf(io[1]) > sense) sense = fabsf(io[1]);
      float mew = sinf(mu + (z.slewMax * paws));
      const bool positive = mew >= 0.0f; if (!positive) mew = -mew;
      const int f = z.flip ? 0 : 1;
      float& sp = z.muSpeed[f]; float& kc = z.muCoef[f];
      if (sense > threshold) {
        const float vary = threshold / sense;
        const float att = sqrtf(fabsf(sp));
        kc = ((kc * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
      } else {
        const float q = sp * sp;
        kc = ((kc * (q - 1.0f)) + 1.0f) / q;
      }
      sp = ((sp * (sp - 1.0f)) + fabsf(sense * release) + fastest) / sp;
      float coef = positive ? kc * kc : sqrtf(fabsf(kc));
      coef = (coef * mew) + (kc * (1.0f - mew));
      z.flip = !z.flip;
      const float dry[2] = {dry0, dry1};
      float sm = 0.0f;
      for (int c = 0; c < 2; c++) {
        float v = io[c] * coef * outputGain;
        if (fix) {
          const float t = (v * z.k[0]) + z.mb[c][0];
          z.mb[c][0] = (v * z.k[1]) - (t * z.k[3]) + z.mb[c][1];
          z.mb[c][1] = (v * z.k[2]) - (t * z.k[4]);
          v = t;
        }
        if (dry_wet != 1.0f) v = (v * dry_wet) + (dry[c] * (1.0f - dry_wet));
        const float sl = fabsf(v - z.last[c]); if (sl > sm) sm = sl;
        io[c] = clipOnly2(v, z.last[c], z.inter[c], z.wp[c], z.wn[c], spacing);
      }
      z.slewMax = sm;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
