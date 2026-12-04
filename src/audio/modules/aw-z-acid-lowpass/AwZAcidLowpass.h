#pragma once
/* ZACIDLOWPASS (MESURES §426) — Airwindows' ZAcidLowpass (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ZAcidLowpass: an « undersampling » lowpass — the signal averaged over each period of « Coupure » and rebuilt by a
 * Bézier curve (« Fonte » mixes in the raw sample at each point) —, « Sous » the lowpassed part, « Sur » the rest;
 * then a drive into a fifth-power soft clip between two 15.5 kHz lowpasses. Every control glided across the block.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwZAcidLowpass {
  enum { P_CUTOFF, P_OVER, P_UNDER, P_MELTDOWN, P_DRIVE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float bz[11]; float iir[2]; float bE[15], bF[15]; float cA, cB, oA, oB, uA, uB, mA, mB, iA, iB, tA, tB; bool init;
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
    const float cutoff = s->p[P_CUTOFF]; (void)cutoff;
    const float over = s->p[P_OVER]; (void)over;
    const float under = s->p[P_UNDER]; (void)under;
    const float meltdown = s->p[P_MELTDOWN]; (void)meltdown;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float output = s->p[P_OUTPUT]; (void)output;
    z.cA = z.cB; z.cB = powf(cutoff, 3.0f) / overallscale;
    z.cB /= (2.0f / powf(overallscale, 0.5f - ((overallscale - 1.0f) * 0.0375f)));
    if (z.cB < 0.0001f) z.cB = 0.0001f; if (z.cB > 1.0f) z.cB = 1.0f;
    z.oA = z.oB; z.oB = over; z.uA = z.uB; z.uB = under; z.mA = z.mB; z.mB = meltdown;
    z.iA = z.iB; z.iB = drive * 10.0f; z.iB *= z.iB; z.iB *= z.iB;
    z.tA = z.tB; z.tB = output;
    if (!z.init) { z.cA = z.cB; z.oA = z.oB; z.uA = z.uB; z.mA = z.mB; z.iA = z.iB; z.tA = z.tB; z.bz[10] = 1.0f; z.init = true; }
    const float iirAmt = 0.00069f / overallscale;
    {
      float f = 15500.0f / s->rate; if (f > 0.45f) f = 0.45f;
      const float K = tanf(3.14159265f * f), norm = 1.0f / (1.0f + K / 0.935f + K * K);
      z.bE[2] = K * K * norm; z.bE[3] = 2.0f * z.bE[2]; z.bE[4] = z.bE[2];
      z.bE[5] = 2.0f * (K * K - 1.0f) * norm; z.bE[6] = (1.0f - K / 0.935f + K * K) * norm;
      for (int x = 2; x < 7; x++) z.bF[x] = z.bE[x];
    }
    int n = frames;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      enum { AL, AR, BL, BR, CL, CR, DL, DR, SL, SR, CY };
      const float t = (float)n-- / frames;
      const float cut = (z.cA * t) + (z.cB * (1.0f - t)), ov = (z.oA * t) + (z.oB * (1.0f - t));
      const float un = (z.uA * t) + (z.uB * (1.0f - t)), me = (z.mA * t) + (z.mB * (1.0f - t));
      const float it = (z.iA * t) + (z.iB * (1.0f - t)), ot = (z.tA * t) + (z.tB * (1.0f - t));
      const float acidTrim = 1.0f - powf(cut * 0.5f, 1.0f / (cut * 0.5f));
      float* bz = z.bz;
      bz[CY] += cut; bz[SL] += l * cut; bz[SR] += r * cut;
      if (bz[CY] > 1.0f) {
        bz[CY] -= 1.0f;
        bz[DL] = bz[CL]; bz[CL] = bz[BL]; bz[BL] = bz[AL]; bz[AL] = (bz[SL] * (1.0f - me)) + (l * me);
        bz[DR] = bz[CR]; bz[CR] = bz[BR]; bz[BR] = bz[AR]; bz[AR] = (bz[SR] * (1.0f - me)) + (r * me);
      }
      const float X = bz[CY] * acidTrim, Y = 1.0f - X;
      const float midL = (bz[DL] * Y * Y * Y) + (bz[CL] * 3.0f * Y * Y * X) + (bz[BL] * 3.0f * Y * X * X) + (bz[AL] * X * X * X);
      const float midR = (bz[DR] * Y * Y * Y) + (bz[CR] * 3.0f * Y * Y * X) + (bz[BR] * 3.0f * Y * X * X) + (bz[AR] * X * X * X);
      float io[2] = {(midL * un) + ((l - midL) * ov), (midR * un) + ((r - midR) * ov)};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        if (it != 1.0f) v *= it;
        if (fabsf(z.iir[c]) < 1.18e-37f) z.iir[c] = 0.0f;
        z.iir[c] = (z.iir[c] * (1.0f - iirAmt)) + (v * iirAmt);
        v -= z.iir[c];
        float* e = z.bE + 7 + c * 4;
        float o = z.bE[2] * v + z.bE[3] * e[0] + z.bE[4] * e[1] - z.bE[5] * e[2] - z.bE[6] * e[3];
        e[1] = e[0]; e[0] = v; e[3] = e[2]; e[2] = o; v = o;
        if (v > 1.0f) v = 1.0f; if (v < -1.0f) v = -1.0f;
        v -= v * v * v * v * v * 0.1768f;
        float* f = z.bF + 7 + c * 4;
        o = z.bF[2] * v + z.bF[3] * f[0] + z.bF[4] * f[1] - z.bF[5] * f[2] - z.bF[6] * f[3];
        f[1] = f[0]; f[0] = v; f[3] = f[2]; f[2] = o; v = o;
        if (ot != 1.0f) v *= ot;
        io[c] = v;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
