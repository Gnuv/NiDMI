#pragma once
/* CONSOLEMCCHANNEL (MESURES §426) — Airwindows' ConsoleMCChannel (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ConsoleMCChannel: ConsoleMDChannel with its treble averaged around the sine stages above 48 kHz and a
 * subsonic follower taken out of the bass.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwConsoleMCChannel {
  enum { P_TREBLE, P_MID_FREQ, P_MID_PEAK, P_BASS, P_PAN, P_FADER, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float pA[2][4][2], pB[2][5][2]; float mpk[2][2002]; int mpc; float f[64]; float prevF, prevA; float bassA, gainA; bool init; float avg[2][3]; float sub[2][2];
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
    z.prevF = -1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline float cnPear(float* p, float x, float f) {
    const float slew = ((x - p[0]) + p[1]) * f * 0.5f;
    p[0] = (f * x) + ((1.0f - f) * (p[0] + p[1]));
    p[1] = slew;
    return p[0];
  }
  static inline float cnSine3(float x, float amt, float k1, float k2, float k3) {   // up to three sine stages
    float w = amt > 1.0f ? 1.0f : amt;
    x = (x * (1.0f - w)) + (sinf(x * 1.57079633f) * w * k1);
    if (amt > 1.0f) {
      w = amt - 1.0f; if (w > 1.0f) w = 1.0f;
      x = (x * (1.0f - w)) + (sinf(x * 1.57079633f) * w * k2);
      if (amt > 2.0f) { w = amt - 2.0f; x = (x * (1.0f - w)) + (sinf(x * 1.57079633f) * w * k3); }
    }
    return x;
  }
  static inline float cnCos(float x, float amt) {   // the cosine stage: expansion
    float w = amt > 1.0f ? 1.0f : amt;
    return x > 0.0f ? (x * (1.0f - w)) + ((1.0f - cosf(x)) * sinf(w)) : (x * (1.0f - w)) + ((-1.0f + cosf(-x)) * sinf(w));
  }
  static inline float cnPanGain(int bits) { return bits >= 17 ? 0.0f : 1.0f / (float)(1 << bits); }

  static inline float claBand(float x, float amt) {   // one sine stage up, one cosine stage down
    if (amt > 0.0f) { const float w = amt > 1.0f ? 1.0f : amt; return (x * (1.0f - w)) + (sinf(x * 1.57079633f) * amt); }
    if (amt < 0.0f) {
      float w = -amt; if (w > 1.0f) w = 1.0f;
      return x > 0.0f ? (x * (1.0f - w)) + ((1.0f - cosf(x * w)) * (1.0f - w)) : (x * (1.0f - w)) + ((-1.0f + cosf(-x * w)) * (1.0f - w));
    }
    return x;
  }
  static inline float claHull(const float* h, int from, int limit, float divisor) {
    int x = from; float b = 0.0f;
    while (x < from + (limit / 2)) { b += h[x] * divisor; x++; }
    b += b * 0.125f;
    while (x < from + limit) { b -= h[x] * 0.125f * divisor; x++; }
    return b;
  }
  static inline float claSub(float s, float& st) {
    const float scale = 0.5f + fabsf(s * 0.5f);
    s = st + (sinf(st - s) * scale);
    st = s * scale;
    return s;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float treble = s->p[P_TREBLE]; (void)treble;
    const float mid_freq = s->p[P_MID_FREQ]; (void)mid_freq;
    const float mid_peak = s->p[P_MID_PEAK]; (void)mid_peak;
    const float bass = s->p[P_BASS]; (void)bass;
    const float pan = s->p[P_PAN]; (void)pan;
    const float fader = s->p[P_FADER]; (void)fader;
    int cycleEnd = (int)floorf(overallscale); if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 3) cycleEnd = 3;
    float fatTreble = (treble * 6.0f) - 3.0f; if (fatTreble < 0.0f) fatTreble /= 3.0f;
    float bassB = (bass * 6.0f) - 3.0f; if (bassB < 0.0f) bassB /= 3.0f;
    const float fT = 0.853f / cycleEnd, fM = 0.026912f / cycleEnd;
    const float fq = powf(mid_freq + 0.16f, 3.0f), am = mid_peak * mid_peak;
    const int maxM = (int)(am * 63.0f) + 1;
    if (fq != z.prevF || am != z.prevA) {
      for (int x = 0; x < maxM; x++) {
        const float env = sinf(((float)(maxM - x) / (float)maxM) * 1.57079633f);
        z.f[x] = (((float)x * fq) < 0.78539816f) ? sinf(((float)x * fq) * 4.0f) * fq * env : cosf((float)x * fq) * fq * env;
      }
      z.prevF = fq; z.prevA = am;
    }
    const float panC = (pan * 2.0f) - 1.0f, panAtt = 1.0f - fabsf(panC);
    int panBits = 20; if (panAtt > 0.0f) panBits = (int)floorf(1.0f / panAtt);
    int bl = 0, br = 0; if (panC > 0.25f) bl += panBits; if (panC < -0.25f) br += panBits;
    bl = bl > 17 ? 17 : bl; br = br > 17 ? 17 : br;
    const float pg[2] = {cnPanGain(bl), cnPanGain(br)};
    const float gainB = fader * 2.0f;
    if (!z.init) { z.bassA = bassB; z.gainA = gainB; z.init = true; }
    const float bassA = z.bassA, gainA = z.gainA;
    z.bassA = bassB; z.gainA = gainB;
    const float subTrim = 0.0046999f / overallscale;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) if (fabsf(z.sub[c][k]) < 1e-30f) z.sub[c][k] = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float tm = (float)(frames - 1 - i) / (float)frames;
      const float gain = (gainA * tm) + (gainB * (1.0f - tm));
      const float bs = (bassA * tm) + (bassB * (1.0f - tm));
      z.mpc++; if (z.mpc < 1 || z.mpc > 2001) z.mpc = 1;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c] * gain;
        float b = v;
        for (int k = 0; k < 4; k++) b = cnPear(z.pA[c][k], b, fT);
        float tr = v - b; v = b;
        for (int k = 0; k < 5; k++) b = cnPear(z.pB[c][k], b, fM);
        float mid = v - b;
        if (overallscale > 1.1f) {
          float av = (tr + z.avg[c][0]) * 0.5f; z.avg[c][0] = tr; tr = av;
          if (overallscale > 2.1f) { av = (tr + z.avg[c][1]) * 0.5f; z.avg[c][1] = tr; tr = av; }
        }
        if (fatTreble > 0.0f) tr = cnSine3(tr, fatTreble, 1.0f, 1.0f, 1.0f);
        if (fatTreble < 0.0f) { tr = tr > 1.0f ? 1.0f : (tr < -1.0f ? -1.0f : tr); tr = cnCos(tr, -fatTreble); }
        if (overallscale > 1.1f) { const float av = (tr + z.avg[c][2]) * 0.5f; z.avg[c][2] = tr; tr = av; }
        float* M = z.mpk[c];
        M[z.mpc] = mid;
        float pk = 0.0f;
        for (int x = 0; x < maxM; x++) {
          int y = x * cycleEnd;
          float acc = 0.0f;
          for (int n = 0; n < cycleEnd; n++, y--) acc += M[(z.mpc - y) + ((z.mpc - y < 1) ? 2001 : 0)];
          pk += acc * z.f[x] * (cycleEnd == 1 ? 1.0f : (cycleEnd == 2 ? 0.5f : 0.333f));
        }
        mid = (pk * am) + ((1.5f - am > 1.0f) ? mid : mid * (1.5f - am));
        b = b > 1.0f ? 1.0f : (b < -1.0f ? -1.0f : b);
        if (bs > 0.0f) b = cnSine3(b, bs, 1.6f, 1.4f, 1.2f);
        if (bs < 0.0f) b = cnCos(b, -bs);
        float sb = b * subTrim;
        for (int k = 0; k < 2; k++) sb = claSub(sb, z.sub[c][k]);
        sb = sb > 0.25f ? 0.25f : (sb < -0.25f ? -0.25f : sb);
        b -= sb * 16.0f;
        v = (b + mid + tr) * pg[c];
        v = v > 1.57079633f ? 1.57079633f : (v < -1.57079633f ? -1.57079633f : v);
        io[c] = sinf(v);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
