#pragma once
/* DYNAMICS (MESURES §426) — Airwindows' Dynamics (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Dynamics: ButterComp's bipolar interleaved compressor (« Compression » up to 35×, « Vitesse ») and a gate that
 * closes along a cosine curve, its hold set by the spacing of zero crossings.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDynamics {
  enum { P_COMP, P_SPEED, P_GATE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ctl[2][2][2]; float tp[2], tn[2]; float zc[2], roller[2], gt[2]; bool wasNeg[2], flip, init;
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
    const float comp = s->p[P_COMP]; (void)comp;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float gate = s->p[P_GATE]; (void)gate;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float inputgain = (comp * comp * comp * comp * comp * 35.0f) + 1.0f;
    float divisor = ((speed * speed * speed * speed) * 0.01f) + 0.0005f;
    divisor /= overallscale;
    const float remainder = divisor; divisor = 1.0f - divisor;
    const float onth = ((gate * gate * gate) / 3.0f) + 0.00018f, offth = onth * 1.1f;
    const float release = 0.028331119964586f, absmax = 220.9f;
    if (!z.init) { for (int c = 0; c < 2; c++) { z.tp[c] = z.tn[c] = 1.0f; for (int a = 0; a < 2; a++) z.ctl[c][a][0] = z.ctl[c][a][1] = 1.0f; } z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const int f = z.flip ? 0 : 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = io[c] * inputgain;
        float ip = v + 1.0f; if (ip < 0.0f) ip = 0.0f;
        float op = ip / 2.0f; if (op > 1.0f) op = 1.0f;
        ip *= ip; z.tp[c] = (z.tp[c] * divisor) + (ip * remainder);
        const float cp = 1.0f / z.tp[c];
        float in_ = -v + 1.0f; if (in_ < 0.0f) in_ = 0.0f;
        float on = in_ / 2.0f; if (on > 1.0f) on = 1.0f;
        in_ *= in_; z.tn[c] = (z.tn[c] * divisor) + (in_ * remainder);
        const float cn = 1.0f / z.tn[c];
        float* k = z.ctl[c][f];
        if (v > 0.0f) k[0] = (k[0] * divisor) + (cp * remainder);
        else k[1] = (k[1] * divisor) + (cn * remainder);
        v *= (k[0] * op) + (k[1] * on);
        v /= inputgain;
        if (dry > 0.0f) { if (z.wasNeg[c]) z.zc[c] = absmax * 0.3f; z.wasNeg[c] = false; }
        else { z.zc[c] += 1.0f; z.wasNeg[c] = true; }
        if (z.zc[c] > absmax) z.zc[c] = absmax;
        if (z.gt[c] == 0.0f) {
          if (fabsf(dry) > onth) { if (z.roller[c] == 0.0f) z.roller[c] = z.zc[c]; else z.roller[c] -= release; }
          else z.roller[c] -= release;
        } else {
          if (fabsf(dry) > offth) { if (z.roller[c] < z.zc[c]) z.roller[c] = z.zc[c]; else z.roller[c] -= release; }
          else z.roller[c] -= release;
        }
        if (z.roller[c] < 0.0f) z.roller[c] = 0.0f;
        if (z.roller[c] < 1.0f) {
          z.gt[c] = z.roller[c];
          const float br = 1.0f - cosf(fabsf(v));
          v = v > 0.0f ? (v * z.gt[c]) + (br * (1.0f - z.gt[c])) : (v * z.gt[c]) - (br * (1.0f - z.gt[c]));
          if (z.gt[c] == 0.0f) v = 0.0f;
        } else z.gt[c] = 1.0f;
        io[c] = dry_wet != 1.0f ? (v * dry_wet) + (dry * (1.0f - dry_wet)) : v;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
