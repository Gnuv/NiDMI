#pragma once
/* FROMTAPE (MESURES §426) — Airwindows' FromTape (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: FromTape: the playback side of a tape — a 26-pole sub-sonic correction (« Poids » how low), a mid roller of three
 * one-poles taking turns with a random cross-blend (« Douceur »), the highs it leaves bent by a cosine curve and
 * taken back out.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwFromTape {
  enum { P_LOUDER, P_SOFTER, P_WEIGHT, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hp[2][26]; float roll[2][3]; int flip; uint32_t seed;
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
    const float louder = s->p[P_LOUDER]; (void)louder;
    const float softer = s->p[P_SOFTER]; (void)softer;
    const float weight = s->p[P_WEIGHT]; (void)weight;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float inputgain = louder * 2.0f;
    const float roll = (1.0f - softer) / overallscale;
    const float iirAmount = (0.004f * (1.0f - weight)) / overallscale, alt = 1.0f - iirAmount;
    const float outputgain = output * 2.0f;
    if (!z.seed) z.seed = 0x9E3779B9u;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.seed ^= z.seed << 13; z.seed ^= z.seed >> 17; z.seed ^= z.seed << 5;
      float randy = ((float)z.seed / 4294967295.0f) * softer;
      const float inv = 1.0f - randy; randy /= 2.0f;
      if (z.flip < 1 || z.flip > 3) z.flip = 1;
      const int k = z.flip - 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float dry = io[c];
        float v = io[c] * inputgain;
        float t = v, sub = 0.0f;
        for (int i = 0; i < 26; i++) { z.hp[c][i] = (z.hp[c][i] * alt) + (t * iirAmount); t -= z.hp[c][i]; sub += z.hp[c][i]; }
        v -= sub;
        float* m = z.roll[c];
        m[k] = (m[k] * (1.0f - roll)) + (v * roll);
        float b = inv * m[k];
        for (int i = 0; i < 3; i++) if (i != k) b += randy * m[i];
        m[k] = b;
        const float hi = v - m[k];
        float br = fabsf(hi) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
        br = 1.0f - cosf(br);
        if (hi > 0.0f) v -= br; else if (hi < 0.0f) v += br;
        v *= outputgain;
        io[c] = (v * dry_wet) + (dry * (1.0f - dry_wet));
      }
      z.flip++;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
