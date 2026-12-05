#pragma once
/* POP (MESURES §426) — Airwindows' Pop (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Pop: a punchy « mu » compressor — the gain reads the quietest of the last six samples, two interleaved followers
 * squared, a sine-curve clip blended by the gain, and a short delay that thickens the input as it compresses.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPop {
  enum { P_INTENSITY, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][10000]; float prev[2][5]; float sp[2][2], co[2][2]; float thicken[2]; int delay; bool flip, init;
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
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float hgo = intensity * intensity * 0.023f;
    const float inv = 1.0f - intensity;
    const float threshold = 1.001f - (1.0f - (inv * inv * inv * inv * inv));
    const float mk = sqrtf(1.0f / threshold);
    const float release = ((intensity * 100000.0f) + 300000.0f) / overallscale;
    int maxdelay = (int)(1450.0f * overallscale); if (maxdelay > 9999) maxdelay = 9999;
    const float fastest = sqrtf(release);
    if (!z.init) { for (int c = 0; c < 2; c++) { z.thicken[c] = 1.0f; for (int a = 0; a < 2; a++) { z.sp[c][a] = 10000.0f; z.co[c][a] = 1.0f; } } z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const int f = z.flip ? 0 : 1;
      const int wr = z.delay;
      z.delay--;
      if (z.delay < 0 || z.delay > maxdelay) z.delay = maxdelay;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = io[c];
        z.d[c][wr < 0 || wr > 9999 ? 0 : wr] = v;
        v = (v * z.thicken[c]) + (z.d[c][z.delay] * (1.0f - z.thicken[c]));
        float* p = z.prev[c];
        float low = v;
        if (fabsf(v) > fabsf(p[0])) low = p[0];
        if (fabsf(low) > fabsf(p[1])) low = (low + p[1]) / 1.99f;
        if (fabsf(low) > fabsf(p[2])) low = (low + p[2]) / 1.98f;
        if (fabsf(low) > fabsf(p[3])) low = (low + p[3]) / 1.97f;
        if (fabsf(low) > fabsf(p[4])) low = (low + p[4]) / 1.96f;
        p[4] = p[3]; p[3] = p[2]; p[2] = p[1]; p[1] = p[0]; p[0] = v;
        v *= mk;
        float punch = 0.95f - fabsf(v * 0.08f); if (punch < 0.65f) punch = 0.65f;
        float& s_ = z.sp[c][f]; float& k = z.co[c][f];
        if (fabsf(low) > threshold) {
          const float vary = threshold / fabsf(low);
          const float att = sqrtf(fabsf(s_));
          k = ((k * (att - 1.0f)) + (vary < threshold ? threshold : vary)) / att;
        } else {
          const float q = s_ * s_;
          k = ((k * (q - 1.0f)) + 1.0f) / q;
        }
        s_ = ((s_ * (s_ - 1.0f)) + fabsf(low * release) + fastest) / s_;
        const float coef = hgo + (k * k);
        v *= coef;
        z.thicken[c] = (1.0f - dry_wet) + (dry_wet * ((coef / 5.0f) + punch));
        float br = fabsf(v); if (br > 1.2533141373155f) br = 1.2533141373155f;
        br = br == 0.0f ? 0.0f : sinf(br * br) / br;
        v = v > 0.0f ? (v * coef) + (br * (1.0f - coef)) : (v * coef) - (br * (1.0f - coef));
        v *= output;
        io[c] = dry_wet < 1.0f ? (dry * (1.0f - dry_wet)) + (v * dry_wet) : v;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
