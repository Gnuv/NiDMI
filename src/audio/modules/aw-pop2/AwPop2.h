#pragma once
/* POP2 (MESURES §426) — Airwindows' Pop2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Pop2: a punchy vari-mu compressor — two coefficient sets taking turns, attack and release as speeds, a squared
 * gain, then ClipOnly2 (the clip held one 44.1 kHz sample late, its overshoot rounded).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPop2 {
  enum { P_COMPRESS, P_ATTACK, P_RELEASE, P_DRIVE, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float coefA[2], coefB[2], speedA[2], speedB[2]; float last[2]; float inter[2][17]; bool posClip[2], negClip[2]; bool flip, init;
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
    const float compress = s->p[P_COMPRESS]; (void)compress;
    const float attack = s->p[P_ATTACK]; (void)attack;
    const float release = s->p[P_RELEASE]; (void)release;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    int spacing = (int)floorf(overallscale);
    if (spacing < 1) spacing = 1; if (spacing > 16) spacing = 16;
    const float ic = 1.0f - compress;
    const float threshold = 1.0f - ((1.0f - (ic * ic)) * 0.9f);
    const float a2 = attack * attack;
    const float atk = ((a2 * a2 * 100000.0f) + 10.0f) * overallscale;
    const float r2 = release * release;
    const float rel = ((r2 * r2 * release * 2000000.0f) + 20.0f) * overallscale;
    const float maxRelease = rel * 4.0f;
    const float preGain = 1.0f / threshold;
    const float makeup = sqrtf(1.0f / threshold) * drive;
    if (!z.init) {
      for (int c = 0; c < 2; c++) { z.coefA[c] = z.coefB[c] = 1.0f; z.speedA[c] = z.speedB[c] = 1000.0f; }
      z.init = true;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = dry * preGain;
        float& co = z.flip ? z.coefA[c] : z.coefB[c];
        float& sp = z.flip ? z.speedA[c] : z.speedB[c];
        if (fabsf(v) > threshold) {
          const float vary = threshold / fabsf(v);
          const float ma = sqrtf(fabsf(sp));
          co = co * (ma - 1.0f);
          co += vary < threshold ? threshold : vary;
          co /= ma;
          sp = ((sp * (sp - 1.0f)) + rel) / sp;
          if (sp > maxRelease) sp = maxRelease;
        } else {
          co = co * ((sp * sp) - 1.0f);
          co = (co + 1.0f) / (sp * sp);
          sp = ((sp * (sp - 1.0f)) + atk) / sp;
        }
        v *= co * co;
        v *= makeup;
        if (v > 4.0f) v = 4.0f; if (v < -4.0f) v = -4.0f;
        float& ls = z.last[c];
        if (z.posClip[c]) {
          if (v < ls) ls = 0.7058208f + (v * 0.2609148f);
          else ls = 0.2491717f + (ls * 0.7390851f);
        }
        z.posClip[c] = false;
        if (v > 0.9549925859f) { z.posClip[c] = true; v = 0.7058208f + (ls * 0.2609148f); }
        if (z.negClip[c]) {
          if (v > ls) ls = -0.7058208f + (v * 0.2609148f);
          else ls = -0.2491717f + (ls * 0.7390851f);
        }
        z.negClip[c] = false;
        if (v < -0.9549925859f) { z.negClip[c] = true; v = -0.7058208f + (ls * 0.2609148f); }
        float* im = z.inter[c];
        im[spacing] = v;
        v = ls;
        for (int x = spacing; x > 0; x--) im[x - 1] = im[x];
        ls = im[0];
        io[c] = (dry * (1.0f - dry_wet)) + (v * dry_wet);
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
