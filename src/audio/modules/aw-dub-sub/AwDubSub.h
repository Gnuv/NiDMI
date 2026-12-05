#pragma once
/* DUBSUB (MESURES §426) — Airwindows' DubSub (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DubSub: a bass enhancer — highs ground by soft folds, each side’s lows through a head-bump resonance and a
 * sub-octave made of it, both added back.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDubSub {
  enum { P_GRIND, P_GRD_OUT, P_XOVER, P_BS_DRIVE, P_BS_VOICE, P_BS_OUT, P_SB_DRIVE, P_SB_VOICE, P_SB_OUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    struct DubBass { float iir[22]; float hb[3], sb[3]; float w, x, y, zz; bool wasNeg, subOct; float lastHB, lastSB; }; float drv[2][2][3]; DubBass bass[2]; float gate[2]; unsigned int rng; bool flip; int bflip;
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
  static inline float dubDrive(float v, float drive) {
    // the grind: soft cubic folds, one per 0.6 of drive, then the rest
    const float glitch = 0.6f;
    float out = drive;
    while (out > glitch) { out -= glitch; v -= v * (fabsf(v) * glitch) * (fabsf(v) * glitch); v *= 1.0f + glitch; }
    v -= v * (fabsf(v) * out) * (fabsf(v) * out);
    return v * (1.0f + out);
  }
  static inline void dubBass(State::DubBass& d, float ata, int bflip, float randy, float clamp, float iirB, float altB, float iirC,
                             float altC, float bassGain, float hbFreq, float subGain, float sbFreq, float& head, float& sub) {
    if (ata > 0.0f) { if (d.wasNeg) d.subOct = !d.subOct; d.wasNeg = false; } else d.wasNeg = true;
    const float inv = 1.0f - randy; randy *= 0.5f;
    for (int k = 0; k < 22; k++) { d.iir[k] = (d.iir[k] * altB) + (ata * iirB); ata -= d.iir[k]; }
    const int b = bflip - 1;
    float* H = d.hb;
    H[b] += ata * bassGain;
    H[b] -= H[b] * H[b] * H[b] * hbFreq;
    H[b] = (H[0] * (b == 0 ? inv : randy)) + (H[1] * (b == 1 ? inv : randy)) + (H[2] * (b == 2 ? inv : randy));
    if (H[b] > 0.0f) H[b] -= clamp;
    if (H[b] < 0.0f) H[b] += clamp;
    float hbv = H[b];
    d.w = (d.w * altB) + (hbv * iirB); hbv -= d.w;
    d.x = (d.x * altB) + (hbv * iirB); hbv -= d.x;
    float sbv = hbv;
    d.y = (d.y * altC) + (sbv * iirC); sbv -= d.y;
    sbv = fabsf(sbv);
    if (!d.subOct) sbv = -sbv;
    float* S = d.sb;
    S[b] += sbv * subGain;
    S[b] -= S[b] * S[b] * S[b] * sbFreq;
    S[b] = (S[0] * (b == 0 ? inv : randy)) + (S[1] * (b == 1 ? inv : randy)) + (S[2] * (b == 2 ? inv : randy));
    if (S[b] > 0.0f) S[b] -= clamp;
    if (S[b] < 0.0f) S[b] += clamp;
    sbv = S[b];
    d.zz = (d.zz * altC) + (sbv * iirC); sbv -= d.zz;
    head = hbv; sub = sbv;
  }
  static inline float dubRand(unsigned int& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)s / 4294967295.0f; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float grind = s->p[P_GRIND]; (void)grind;
    const float grd_out = s->p[P_GRD_OUT]; (void)grd_out;
    const float xover = s->p[P_XOVER]; (void)xover;
    const float bs_drive = s->p[P_BS_DRIVE]; (void)bs_drive;
    const float bs_voice = s->p[P_BS_VOICE]; (void)bs_voice;
    const float bs_out = s->p[P_BS_OUT]; (void)bs_out;
    const float sb_drive = s->p[P_SB_DRIVE]; (void)sb_drive;
    const float sb_voice = s->p[P_SB_VOICE]; (void)sb_voice;
    const float sb_out = s->p[P_SB_OUT]; (void)sb_out;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float driveone = (grind * 3.0f) * (grind * 3.0f);
    const float driveoutput = (grd_out * 2.0f) - 1.0f;
    const float iirAmount = ((xover * 0.33f) + 0.1f) / overallscale;
    const float bassGain = bs_drive * 0.1f;
    const float hbFreq = ((bs_voice * 0.1f) + 0.0001f) / overallscale;
    const float iirB = hbFreq / 44.1f, altB = 1.0f - iirB;
    const float bassOut = (bs_out * 2.0f) - 1.0f;
    const float subGain = sb_drive * 0.1f;
    const float sbFreq = ((sb_voice * 0.1f) + 0.0001f) / overallscale;
    const float iirC = sbFreq / 44.1f, altC = 1.0f - iirC;
    const float subOut = (sb_out * 2.0f) - 1.0f;
    if (z.rng == 0) z.rng = 2463534242u;
    if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      float clamp[2];
      for (int c = 0; c < 2; c++) {
        z.gate[c] += fabsf(io[c] * 10.0f); z.gate[c] -= 0.001f;
        if (z.gate[c] > 1.0f) z.gate[c] = 1.0f; if (z.gate[c] < 0.0f) z.gate[c] = 0.0f;
        clamp[c] = (1.0f - z.gate[c]) * 0.00001f;
      }
      float ata[2], v[2];
      const int f = z.flip ? 0 : 1;
      for (int c = 0; c < 2; c++) {
        float s = io[c];
        for (int k = 0; k < 3; k++) { float& d = z.drv[c][f][k]; d = (d * (1.0f - iirAmount)) + (s * iirAmount); s -= d; }
        ata[c] = io[c] - s;
        if (s > 1.0f) s = 1.0f; if (s < -1.0f) s = -1.0f;
        v[c] = dubDrive(s, driveone);
      }
      float o[2];
      for (int c = 0; c < 2; c++) {
        float head, sub;
        dubBass(z.bass[c], ata[c], z.bflip, dubRand(z.rng) * 0.111f, clamp[c], iirB, altB, iirC, altC,
                bassGain, hbFreq, subGain, sbFreq, head, sub);
        float w = v[c] * driveoutput;
        w += (head + z.bass[c].lastHB) * bassOut;
        w += (sub + z.bass[c].lastSB) * subOut;
        z.bass[c].lastHB = head; z.bass[c].lastSB = sub;
        o[c] = dry_wet != 1.0f ? (w * dry_wet) + (io[c] * (1.0f - dry_wet)) : w;
      }
      z.flip = !z.flip;
      z.bflip++; if (z.bflip < 1 || z.bflip > 3) z.bflip = 1;
      l = o[0]; r = o[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
