#pragma once
/* MULTIBANDDISTORTION (MESURES §426) — Airwindows' MultiBandDistortion (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: MultiBandDistortion: a two-band distortion — a one-pole crossover, each band gained and sine-clipped above its
 * own threshold (Hard: softer to harder), the bands and the dry mixed by their matrix levels; run twice, on
 * the sample and on a halfway sample, the difference smoothed by an Atari-style anti-alias (ATA).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwMultiBandDistortion {
  enum { P_FREQ, P_H_GAIN, P_L_GAIN, P_H_HARD, P_L_HARD, P_H_MIX, P_L_MIX, P_STABLE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float l1[2], l2[2], l3[2]; float iA[2], iB[2]; float aA[2], aB[2]; bool flip;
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
  static inline float mbdClip(float t, float th, float hard) {
    if (fabsf(t) > th) {
      float b = (fabsf(t) - th) * hard;
      if (b > 1.5707963267949f) b = 1.5707963267949f;
      b = sinf(b) / hard;
      t = t > 0.0f ? b + th : -(b + th);
    }
    return t;
  }
  static inline float mbdAta(float* A, float* B, bool flip, float c, float decay) {
    if (flip) { *A *= decay; *B *= decay; *A += c; *B -= c; c = *A; }
    else { *B *= decay; *A *= decay; *B += c; *A -= c; c = *B; }
    return c * decay;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float freq = s->p[P_FREQ]; (void)freq;
    const float h_gain = s->p[P_H_GAIN]; (void)h_gain;
    const float l_gain = s->p[P_L_GAIN]; (void)l_gain;
    const float h_hard = s->p[P_H_HARD]; (void)h_hard;
    const float l_hard = s->p[P_L_HARD]; (void)l_hard;
    const float h_mix = s->p[P_H_MIX]; (void)h_mix;
    const float l_mix = s->p[P_L_MIX]; (void)l_mix;
    const float stable = s->p[P_STABLE]; (void)stable;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float iirAmount = (freq * freq * freq) / overallscale;
    const float gainH = powf(10.0f, (h_gain * 48.0f) / 20.0f), gainL = powf(10.0f, (l_gain * 48.0f) / 20.0f);
    const float thH = h_hard, thL = l_hard;
    const float hardH = thH < 1.0f ? 1.0f / (1.0f - thH) : 1.0e21f;
    const float hardL = thL < 1.0f ? 1.0f / (1.0f - thL) : 1.0e21f;
    float oH = h_mix, oL = l_mix, oD = stable * 0.597f;
    const float trim = oH + oL + oD;
    oH *= trim; oL *= trim; oD *= trim;
    const float og = powf(10.0f, ((output - 1.0f) * 48.0f) / 20.0f);
    const float tweak = 0.0414213562373095f, decay = 0.915965594177219f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        const float v = io[c];
        const float half = (v + z.l1[c] + ((-z.l2[c] + z.l3[c]) * tweak)) / 2.0f;
        z.l3[c] = z.l2[c]; z.l2[c] = z.l1[c]; z.l1[c] = v;
        z.iA[c] = (z.iA[c] * (1.0f - iirAmount)) + (half * iirAmount);
        const float hw = (mbdClip(z.iA[c] * gainL, thL, hardL) * oL) + (mbdClip((half - z.iA[c]) * gainH, thH, hardH) * oH);
        z.iB[c] = (z.iB[c] * (1.0f - iirAmount)) + (v * iirAmount);
        const float w = (mbdClip(z.iB[c] * gainL, thL, hardL) * oL) + (mbdClip((v - z.iB[c]) * gainH, thH, hardH) * oH);
        const float hd = mbdAta(&z.aA[c], &z.aB[c], z.flip, hw - half, decay);
        const float dd = mbdAta(&z.aA[c], &z.aB[c], z.flip, w - v, decay);
        io[c] = ((v * oD) + dd + hd) * og;
      }
      z.flip = !z.flip;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
