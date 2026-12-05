#pragma once
/* VARIMU (MESURES §426) — Airwindows' VariMu (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: VariMu: a « mu » compressor on the squared signal (the smaller of this sample and the last), two interleaved
 * gain followers whose speed follows the level, the gain curve half linear and half squared, and an automatic
 * makeup.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwVariMu {
  enum { P_INTENSITY, P_SPEED, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float sp[2][2], co[2][2]; float prev[2]; bool flip, init;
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
    const float intensity = s->p[P_INTENSITY]; (void)intensity;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float os2 = overallscale * 2.0f;
    const float inv = 1.0f - intensity;
    const float threshold = 1.001f - (1.0f - (inv * inv * inv));
    float mk = sqrtf(1.0f / threshold);
    mk = sqrtf((mk + sqrtf(mk)) / 2.0f);
    const float outv = sqrtf(mk) * output;
    const float release = powf(1.15f - speed, 5.0f) * 32768.0f / os2;
    const float fastest = sqrtf(release);
    if (!z.init) { for (int c = 0; c < 2; c++) for (int a = 0; a < 2; a++) { z.sp[c][a] = 10000.0f; z.co[c][a] = 1.0f; } z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const int f = z.flip ? 0 : 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = io[c];
        const float sq = fabsf(v) > fabsf(z.prev[c]) ? z.prev[c] * z.prev[c] : v * v;
        z.prev[c] = v;
        v *= mk;
        float& s_ = z.sp[c][f]; float& k = z.co[c][f];
        if (fabsf(sq) > threshold) {
          const float vary = threshold / fabsf(sq);
          const float att = sqrtf(fabsf(s_));
          k = ((k * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
        } else {
          const float q = s_ * s_;
          k = ((k * (q - 1.0f)) + 1.0f) / q;
        }
        s_ = ((s_ * (s_ - 1.0f)) + fabsf(sq * release) + fastest) / s_;
        v *= (k + (k * k)) / 2.0f;
        if (outv < 1.0f) v *= outv;
        io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
