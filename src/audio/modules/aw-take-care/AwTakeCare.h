#pragma once
/* TAKECARE (MESURES §426) — Airwindows' TakeCare (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: TakeCare: a reverb of nine vibrating delay lines per side, three by three crossed, run at a lower rate
 * (Derez, stepped to the left of centre, smooth to the right) — Speed and Rando move them, Depth sets how far,
 * Regen feeds back, Buffer sets their length.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwTakeCare {
  enum { P_SPEED, P_RANDO, P_DEPTH, P_REGEN, P_DEREZ, P_BUFFER, P_OUTPUT, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float a[2][9][13005]; int cc[2][9]; float f3[2][3]; float avg[2];
    float bz[2][9]; float cyc; float rotate, oldfpd, vibDepth, derezA, outA, wetA; int buf; bool init;
    float lastS[2]; bool wasPos[2], wasNeg[2]; uint32_t fpd[2];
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
    for (int c = 0; c < 2; c++) for (int k = 0; k < 9; k++) z.cc[c][k] = 1;
    z.cyc = 1.0f; z.oldfpd = 0.4294967295f; z.buf = 8192; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline int tcStep(int c, int buf) { c++; return (c < 0 || c > buf) ? 0 : c; }
  static inline float tcRead(const float* a, int c, float m, int buf) {
    const float fr = m - floorf(m);
    const float p = c + m, p1 = p + 1.0f;
    return (a[(int)(p - ((p > buf) ? buf + 1 : 0))] * (1.0f - fr)) + (a[(int)(p1 - ((p1 > buf) ? buf + 1 : 0))] * fr);
  }
  static inline float tcClip(float v, float& last, bool& wasPos, bool& wasNeg) {
    v = v < -4.0f ? -4.0f : (v > 4.0f ? 4.0f : v);
    if (wasPos) { if (v < last) last = 0.79f + (v * 0.2f); else last = 0.2f + (last * 0.79f); }
    wasPos = false;
    if (v > 0.99f) { wasPos = true; v = 0.79f + (last * 0.2f); }
    if (wasNeg) { if (v > last) last = -0.79f + (v * 0.2f); else last = -0.2f + (last * 0.79f); }
    wasNeg = false;
    if (v < -0.99f) { wasNeg = true; v = -0.79f + (last * 0.2f); }
    last = v;
    return v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float rando = s->p[P_RANDO]; (void)rando;
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float regen = s->p[P_REGEN]; (void)regen;
    const float derez = s->p[P_DEREZ]; (void)derez;
    const float buffer = s->p[P_BUFFER]; (void)buffer;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float vibSpeed = powf(speed, 5.0f) * 0.1f;
    const float vibRandom = powf(rando, 3.0f) * 0.99f;
    const float targetDepth = depth * depth * 0.5f;
    const float reg3n = regen * 0.0625f;
    float derezB = derez * 2.0f;
    bool stepped = true;
    if (derezB > 1.0f) { stepped = false; derezB = 1.0f - (derezB - 1.0f); }
    derezB = derezB / overallscale; derezB = derezB < 0.0005f ? 0.0005f : (derezB > 1.0f ? 1.0f : derezB);
    const int bezFraction = (int)(1.0f / derezB);
    float bezTrim = (float)bezFraction / (bezFraction + 1.0f);
    if (stepped) { derezB = 1.0f / bezFraction; bezTrim = 1.0f - (derezB * bezTrim); }
    else { derezB /= (2.0f / powf(overallscale, 0.5f - ((overallscale - 1.0f) * 0.0375f))); bezTrim = 1.0f - powf(derezB * 0.5f, 1.0f / (derezB * 0.5f)); }
    const int targetBuf = (int)(powf(buffer, 3.0f) * 12744.0f) + 256;
    const float wetB = 1.0f - ((1.0f - dry_wet) * (1.0f - dry_wet));
    if (!z.init) { z.derezA = derezB; z.outA = output; z.wetA = wetB; z.init = true; }
    const float derezA = z.derezA, outA = z.outA, wetA = z.wetA;
    z.derezA = derezB; z.outA = output; z.wetA = wetB;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      const float tm = (float)(frames - 1 - i) / (float)frames;
      const float dz = (derezA * tm) + (derezB * (1.0f - tm));
      const float gain = (outA * tm) + (output * (1.0f - tm));
      const float wet = (wetA * tm) + (wetB * (1.0f - tm));
      float io[2] = {l, r};
      const float dry[2] = {l, r};
      for (int c = 0; c < 2; c++) { uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5; }
      // bz per side: Samp, In, AvgInSamp, A, B, C, AvgOutSamp
      z.cyc += dz;
      for (int c = 0; c < 2; c++) { z.bz[c][0] += (io[c] + z.bz[c][1]) * dz; z.bz[c][1] = io[c]; }
      if (z.cyc > 1.0f) {
        if (stepped) z.cyc = 0.0f; else z.cyc -= 1.0f;
        float v[2];
        for (int c = 0; c < 2; c++) { v[c] = (z.bz[c][0] + z.bz[c][2]) * 0.5f; z.bz[c][2] = z.bz[c][0]; }
        z.rotate += z.oldfpd * vibSpeed;
        if (z.rotate > 6.28318531f) { z.rotate -= 6.28318531f; z.oldfpd = (1.0f - vibRandom) + (((float)z.fpd[0] * 0.000000000618f) * vibRandom); }
        z.vibDepth = (z.vibDepth * 0.99f) + (targetDepth * 0.01f);
        if (z.buf < targetBuf) z.buf++;
        if (z.buf > targetBuf) z.buf--;
        const int buf = z.buf;
        float m[9];
        for (int k = 0; k < 9; k++) m[k] = (sinf(z.rotate + (0.34906585f * k)) + 1.0f) * z.vibDepth * buf;
        for (int c = 0; c < 2; c++) { float x = v[c] * 0.5f; x = x < -1.57079633f ? -1.57079633f : (x > 1.57079633f ? 1.57079633f : x); v[c] = sinf(x); }
        // the lines, upstream's letters: L A..I = a[0][0..8], R A..I = a[1][0..8]; m by letter
        float (*L)[13005] = z.a[0]; float (*R)[13005] = z.a[1]; int* cl = z.cc[0]; int* cr = z.cc[1];
        #define TC_FB(x) ((x) * reg3n < -3.14159265f ? -3.14159265f : ((x) * reg3n > 3.14159265f ? 3.14159265f : (x) * reg3n))
        L[0][cl[0]] = v[0] + TC_FB(z.f3[0][0]); L[1][cl[1]] = v[0] + TC_FB(z.f3[0][1]); L[2][cl[2]] = v[0] + TC_FB(z.f3[0][2]);
        R[2][cr[2]] = v[1] + TC_FB(z.f3[1][0]); R[5][cr[5]] = v[1] + TC_FB(z.f3[1][1]); R[8][cr[8]] = v[1] + TC_FB(z.f3[1][2]);
        #undef TC_FB
        cl[0] = tcStep(cl[0], buf); cl[1] = tcStep(cl[1], buf); cl[2] = tcStep(cl[2], buf);
        cr[2] = tcStep(cr[2], buf); cr[5] = tcStep(cr[5], buf); cr[8] = tcStep(cr[8], buf);
        const float oAL = tcRead(L[0], cl[0], m[0], buf), oBL = tcRead(L[1], cl[1], m[1], buf), oCL = tcRead(L[2], cl[2], m[2], buf);
        const float oCR = tcRead(R[2], cr[2], m[2], buf), oFR = tcRead(R[5], cr[5], m[5], buf), oIR = tcRead(R[8], cr[8], m[8], buf);
        L[3][cl[3]] = ((oBL + oCL) * -2.0f) + oAL; L[4][cl[4]] = ((oAL + oCL) * -2.0f) + oBL; L[5][cl[5]] = ((oAL + oBL) * -2.0f) + oCL;
        R[1][cr[1]] = ((oFR + oIR) * -2.0f) + oCR; R[4][cr[4]] = ((oCR + oIR) * -2.0f) + oFR; R[7][cr[7]] = ((oCR + oFR) * -2.0f) + oIR;
        cl[3] = tcStep(cl[3], buf); cl[4] = tcStep(cl[4], buf); cl[5] = tcStep(cl[5], buf);
        cr[1] = tcStep(cr[1], buf); cr[4] = tcStep(cr[4], buf); cr[7] = tcStep(cr[7], buf);
        const float oDL = tcRead(L[3], cl[3], m[3], buf), oEL = tcRead(L[4], cl[4], m[4], buf), oFL = tcRead(L[5], cl[5], m[5], buf);
        const float oBR = tcRead(R[1], cr[1], m[1], buf), oER = tcRead(R[4], cr[4], m[4], buf), oHR = tcRead(R[7], cr[7], m[7], buf);
        L[6][cl[6]] = ((oEL + oFL) * -2.0f) + oDL; L[7][cl[7]] = ((oDL + oFL) * -2.0f) + oEL; L[8][cl[8]] = ((oDL + oEL) * -2.0f) + oFL;
        R[0][cr[0]] = ((oER + oHR) * -2.0f) + oBR; R[3][cr[3]] = ((oBR + oHR) * -2.0f) + oER; R[6][cr[6]] = ((oBR + oER) * -2.0f) + oHR;
        cl[6] = tcStep(cl[6], buf); cl[7] = tcStep(cl[7], buf); cl[8] = tcStep(cl[8], buf);
        cr[0] = tcStep(cr[0], buf); cr[3] = tcStep(cr[3], buf); cr[6] = tcStep(cr[6], buf);
        const float oGL = tcRead(L[6], cl[6], m[6], buf), oHL = tcRead(L[7], cl[7], m[7], buf), oIL = tcRead(L[8], cl[8], m[8], buf);
        const float oAR = tcRead(R[0], cr[0], m[0], buf), oDR = tcRead(R[3], cr[3], m[3], buf), oGR = tcRead(R[6], cr[6], m[6], buf);
        const float fL = ((oGR + oHR) * -2.0f) + oIR, fR = ((oAL + oDL) * -2.0f) + oGL;
        z.f3[0][0] = z.f3[0][1] = z.f3[0][2] = fL;
        z.f3[1][0] = z.f3[1][1] = z.f3[1][2] = fR;
        v[0] = (oGL + oHL + oIL) * 0.03125f;
        v[1] = (oAR + oDR + oGR) * 0.03125f;
        for (int c = 0; c < 2; c++) {
          z.f3[c][0] = (z.f3[c][0] * 3.0f + fabsf(z.avg[c])) * 0.25f; z.avg[c] = z.f3[c][0];
          v[c] = tcClip(v[c], z.lastS[c], z.wasPos[c], z.wasNeg[c]);
          v[c] = asinf(v[c] * 0.7f);
          float* B = z.bz[c];
          B[5] = B[4]; B[4] = B[3]; B[3] = v[c]; B[0] = 0.0f;
        }
      }
      const float X = z.cyc * bezTrim;
      for (int c = 0; c < 2; c++) {
        float* B = z.bz[c];
        const float CB = (B[5] * (1.0f - X)) + (B[4] * X);
        const float BA = (B[4] * (1.0f - X)) + (B[3] * X);
        const float CBA = (B[4] + (CB * (1.0f - X)) + (BA * X)) * -0.25f;
        float v = CBA + B[6]; B[6] = CBA;
        v *= gain;
        io[c] = (v * wet) + (dry[c] * (1.0f - wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
