#pragma once
/* DUBLY2 (MESURES §425) — Airwindows' Dubly2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Dubly with its every stage at hand: how much and where the encode boosts, a tape drive between,
 * how much and where the decode cuts, a pad.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubly2 {
  enum { P_ENC_AMT, P_ENC_FREQ, P_TAPE_DRV, P_DEC_AMT, P_DEC_FREQ, P_OUT_PAD, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float enc[2], dec[2];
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
  static inline float dbLog(float d) {
    if (d > 1.0f) d = 1.0f; if (d < -1.0f) d = -1.0f;
    if (d > 0.0f) return logf(1.0f + 255.0f * d) / 2.40823996531f;
    if (d < 0.0f) return -logf(1.0f - 255.0f * d) / 2.40823996531f;
    return 0.0f;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float enc_amt = s->p[P_ENC_AMT]; (void)enc_amt;
    const float enc_freq = s->p[P_ENC_FREQ]; (void)enc_freq;
    const float tape_drv = s->p[P_TAPE_DRV]; (void)tape_drv;
    const float dec_amt = s->p[P_DEC_AMT]; (void)dec_amt;
    const float dec_freq = s->p[P_DEC_FREQ]; (void)dec_freq;
    const float out_pad = s->p[P_OUT_PAD]; (void)out_pad;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float dublyAmount = enc_amt * enc_amt * enc_amt * 0.25f, iirEnc = enc_freq / overallscale;
    const float tapeDrv = (tape_drv * 2.0f) + 1.0f;
    const float outlyAmount = dec_amt * dec_amt * dec_amt * 0.25f, iirDec = dec_freq / overallscale;
    float outPad = (out_pad * 2.0f) + 1.0f; if (tapeDrv > 1.0f) outPad += 0.005f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        z.enc[c] = (z.enc[c] * (1.0f - iirEnc)) + (x[c] * iirEnc);
        x[c] += dbLog(x[c] - z.enc[c]) * dublyAmount;
        if (tapeDrv > 1.0f) x[c] *= tapeDrv;
        x[c] = sinf(x[c] > 1.57079633f ? 1.57079633f : (x[c] < -1.57079633f ? -1.57079633f : x[c]));
        if (outPad > 1.0f) x[c] /= outPad;
        z.dec[c] = (z.dec[c] * (1.0f - iirDec)) + (x[c] * iirDec);
        x[c] -= dbLog(x[c] - z.dec[c]) * outlyAmount;
        if (dry_wet != 1.0f) x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
