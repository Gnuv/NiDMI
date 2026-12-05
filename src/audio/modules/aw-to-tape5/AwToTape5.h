#pragma once
/* TOTAPE5 (MESURES §426) — Airwindows' ToTape5 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ToTape5: input drive, a softened high roll-off in three randomly blended rollers, a sine saturation, a head
 * bump through a short allpass (Fatter), flutter, and 26 very slow highpasses taking out the subsonics.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwToTape5 {
  enum { P_LOUDER, P_SOFTER, P_FATTER, P_FLUTTER, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][1000]; float e[2][1000]; float roll[2][3], bump[2][3]; float minBump[2]; float iir[2][26];
    float tmp[4]; int gcount, hcount, flip; float rateof, sweep, nextmax; uint32_t fpd[2];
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
    z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u; z.nextmax = 0.5f; z.flip = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float louder = s->p[P_LOUDER]; (void)louder;
    const float softer = s->p[P_SOFTER]; (void)softer;
    const float fatter = s->p[P_FATTER]; (void)fatter;
    const float flutter = s->p[P_FLUTTER]; (void)flutter;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float fpOld = 0.618033988749894848f, trim = 0.211324865405187117f;
    const float inputgain = powf(louder + 1.0f, 3.0f);
    const float soft = softer * softer;
    const float tempRandy = 0.06f + (soft / 10.0f);
    const float roll = (1.0f - (soft * 0.45f)) / overallscale;
    float hb = fatter * fatter;
    const int maxdelay = (int)floorf(((hb + 0.3f) * 2.2f) * overallscale);
    hb *= fabsf(hb);
    const float hbFreq = 0.044f / overallscale;
    const float iirAmount = 0.000001f / overallscale, altAmount = 1.0f - iirAmount;
    const float iirHB = 0.0001f / overallscale, altHB = 1.0f - iirAmount;
    const float dep = flutter * flutter * overallscale;
    const float fluttertrim = 0.005f / overallscale, sweeptrim = (0.0006f * dep) / overallscale;
    const float newrate = 0.005f / overallscale, oldrate = 1.0f - newrate;
    for (int c = 0; c < 2; c++) for (int k = 0; k < 26; k++) if (fabsf(z.iir[c][k]) < 1e-30f) z.iir[c][k] = 0.0f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      const float dry[2] = {l, r};
      const float flr = (float)z.fpd[0] / 4294967295.0f;
      float randy = flr * tempRandy;
      const float invrandy = 1.0f - randy;
      randy /= 2.0f;
      if (z.gcount < 0 || z.gcount > 300) z.gcount = 300;
      int count = z.gcount;
      for (int c = 0; c < 2; c++) z.d[c][count + 301] = z.d[c][count] = io[c];
      z.gcount--;
      if (dep != 0.0f) {
        const float offset = (1.0f + sinf(z.sweep)) * dep;
        count += (int)floorf(offset);
        const float fr = offset - floorf(offset);
        for (int c = 0; c < 2; c++) {
          const float* D = z.d[c];
          io[c] = (D[count] * (1.0f - fr)) + (D[count + 1] * fr) - ((D[count + 2] * fr) * trim);
        }
        z.rateof = (z.nextmax * newrate) + (z.rateof * oldrate);
        z.sweep += z.rateof * fluttertrim;
        z.sweep += z.sweep * sweeptrim;
        if (z.sweep >= 6.28318531f) { z.sweep = 0.0f; z.nextmax = 0.02f + (flr * 0.98f); }
      }
      if (z.flip < 1 || z.flip > 3) z.flip = 1;
      const int a = z.flip - 1;
      for (int c = 0; c < 2; c++) {
        float v = io[c] * inputgain;
        float* R = z.roll[c]; float* B = z.bump[c];
        R[a] = (R[a] * (1.0f - roll)) + (v * roll);
        float sR = 0.0f, sB = 0.0f;
        for (int k = 0; k < 3; k++) { sR += (k == a ? invrandy : randy) * R[k]; }
        R[a] = sR;
        const float highs = v - R[a];
        B[a] += v * 0.05f;
        B[a] -= B[a] * B[a] * B[a] * hbFreq;
        for (int k = 0; k < 3; k++) { sB += (k == a ? invrandy : randy) * B[k]; }
        B[a] = sB;
        float sub = highs;
        float br = fabsf(sub) * 1.57079633f; if (br > 1.57079633f) br = 1.57079633f;
        br = 1.0f - cosf(br);
        if (sub > 0.0f) sub = br; else if (sub < 0.0f) sub = -br;
        v -= sub;
        br = fabsf(v); if (br > 1.57079633f) br = 1.57079633f; br = sinf(br);
        v = v > 0.0f ? br : (v < 0.0f ? -br : v);
        float head = B[0] + B[1] + B[2];
        int ap = z.hcount - 1;
        if (ap < 0 || ap > maxdelay) ap = maxdelay;
        head -= z.e[c][ap] * fpOld;
        z.e[c][z.hcount] = head;
        v *= fpOld;
        io[c] = v;
        z.tmp[c * 2] = head; z.tmp[c * 2 + 1] = sub;   // the allpass steps once both channels have written
      }
      z.hcount--; if (z.hcount < 0 || z.hcount > maxdelay) z.hcount = maxdelay;
      for (int c = 0; c < 2; c++) {
        float head = z.tmp[c * 2] + z.e[c][z.hcount];
        float sub = z.tmp[c * 2 + 1] - (head * (hb + z.minBump[c]));
        float t = io[c];
        z.minBump[c] = (z.minBump[c] * altHB) + (fabsf(io[c]) * iirHB);
        if (z.minBump[c] > 0.01f) z.minBump[c] = 0.01f;
        float* I = z.iir[c];
        for (int k = 0; k < 26; k++) { I[k] = (I[k] * altAmount) + (t * iirAmount); t -= I[k]; sub += I[k]; }
        float v = (io[c] - sub) * output;
        io[c] = (v * dry_wet) + (dry[c] * (1.0f - dry_wet));
        uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
      }
      z.flip++;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
