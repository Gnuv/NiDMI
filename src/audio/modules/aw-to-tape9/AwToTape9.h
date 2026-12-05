#pragma once
/* TOTAPE9 (MESURES §426) — Airwindows' ToTape9 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: ToTape9: ToTape8 with hysteresis, the highs darkened by slew around a polynomial saturation instead of
 * the roll-off and the sine, the head bump on everything, and ClipOnly3 (a noisy, slew-aware clip).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwToTape9 {
  enum { P_INPUT, P_TILT, P_SHAPE, P_FLUTTER, P_FLUT_SPD, P_BIAS, P_HEAD_BMP, P_HEAD_FRQ, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float enc[2], encAvg[2], encComp[2], dec[2], decAvg[2], decComp[2]; float d[2][1002]; float sweep[2], nextmax[2];
    int gcount; float gs[9][2]; float hys[2]; float av[2][5][32], po[2][5][32]; float lastDark[2]; int avgPos; float hb[2];
    float sA[2][2], sB[2][2]; float last[2]; float inter[2][18]; float slew[2][34]; bool wasPos[2], wasNeg[2]; uint32_t fpd[2];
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
    z.sweep[0] = z.sweep[1] = 3.14159265f; z.nextmax[0] = z.nextmax[1] = 0.5f; z.fpd[0] = 2756923396u; z.fpd[1] = 1513586337u;
    z.encComp[0] = z.encComp[1] = z.decComp[0] = z.decComp[1] = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static inline void ttCoef(float* q, float f, float res) {   // bandpass a0, a2, b1, b2 (a1 zero)
    const float K = tanf(3.14159265f * f);
    const float norm = 1.0f / (1.0f + K / res + K * K);
    q[0] = K / res * norm; q[1] = -q[0];
    q[2] = 2.0f * (K * K - 1.0f) * norm; q[3] = (1.0f - K / res + K * K) * norm;
  }
  static inline float ttBq(const float* q, float* s, float x) {
    const float o = (x * q[0]) + s[0];
    s[0] = -(o * q[2]) + s[1];
    s[1] = (x * q[1]) - (o * q[3]);
    return o;
  }
  static inline float ttDubly(float x) {   // upstream's mu-law of the highs
    x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    const float m = logf(1.0f + (255.0f * fabsf(x))) / 2.40823996531f;
    return x > 0.0f ? m : (x < 0.0f ? -m : 0.0f);
  }
  static inline float ttClip2(float v, float& last, bool& wasPos, bool& wasNeg, float* inter, int spacing) {   // ClipOnly2
    v = v > 4.0f ? 4.0f : (v < -4.0f ? -4.0f : v);
    if (wasPos) { if (v < last) last = 0.7058208f + (v * 0.2609148f); else last = 0.2491717f + (last * 0.7390851f); }
    wasPos = false;
    if (v > 0.9549925859f) { wasPos = true; v = 0.7058208f + (last * 0.2609148f); }
    if (wasNeg) { if (v > last) last = -0.7058208f + (v * 0.2609148f); else last = -0.2491717f + (last * 0.7390851f); }
    wasNeg = false;
    if (v < -0.9549925859f) { wasNeg = true; v = -0.7058208f + (last * 0.2609148f); }
    inter[spacing] = v;
    v = last;
    for (int k = spacing; k > 0; k--) inter[k - 1] = inter[k];
    last = inter[0];
    return v;
  }

  static inline float ttDubly2(float v, float& iir, float& avg, float& comp, float F, float k1, float k2, float amt) {
    iir = (iir * (1.0f - F)) + (v * F);
    float hp = ((v - iir) * k1) + avg;
    avg = (v - iir) * k2;
    hp = hp > 1.0f ? 1.0f : (hp < -1.0f ? -1.0f : hp);
    float d = fabsf(hp);
    if (d > 0.0f) {
      const float adj = logf(1.0f + (255.0f * d)) / 2.40823996531f;
      if (adj > 0.0f) d /= adj;
      comp = (comp * (1.0f - F)) + (d * F);
      v += (hp * comp) * amt;
    }
    return v;
  }

  static inline float tt9Dark(float (*a)[32], float v, int slewsing, int pos) {   // the averages of 32, 16, 8, 4, 2
    static const int N[5] = {32, 16, 8, 4, 2};
    for (int k = 0; k < 5; k++) if (slewsing > N[k] - 1) {
      a[k][pos % N[k]] = v;
      float s = 0.0f; for (int x = 0; x < N[k]; x++) s += a[k][x];
      v = s / N[k];
    }
    return v;
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float input = s->p[P_INPUT]; (void)input;
    const float tilt = s->p[P_TILT]; (void)tilt;
    const float shape = s->p[P_SHAPE]; (void)shape;
    const float flutter = s->p[P_FLUTTER]; (void)flutter;
    const float flut_spd = s->p[P_FLUT_SPD]; (void)flut_spd;
    const float bias = s->p[P_BIAS]; (void)bias;
    const float head_bmp = s->p[P_HEAD_BMP]; (void)head_bmp;
    const float head_frq = s->p[P_HEAD_FRQ]; (void)head_frq;
    const float output = s->p[P_OUTPUT]; (void)output;
    int spacing = (int)floorf(overallscale); if (spacing < 1) spacing = 1; if (spacing > 15) spacing = 15;
    const float inGain = powf(input * 2.0f, 2.0f);
    const float dublyAmt = tilt * 2.0f;
    float outlyAmt = (1.0f - tilt) * -2.0f; if (outlyAmt < -1.0f) outlyAmt = -1.0f;
    const float encF = (1.0f - shape) / overallscale, decF = shape / overallscale;
    float flutDepth = powf(flutter, 6.0f) * overallscale * 50.0f; if (flutDepth > 498.0f) flutDepth = 498.0f;
    const float flutF = (0.02f * powf(flut_spd, 3.0f)) / overallscale;
    const float bs = (bias * 2.0f) - 1.0f;
    float under = (powf(bs, 4.0f) * 0.25f) / overallscale;
    float over = powf(1.0f - bs, 3.0f) / overallscale;
    if (bs > 0.0f) under = 0.0f;
    if (bs < 0.0f) over = 1.0f / overallscale;
    float thr[9];
    for (int k = 8; k >= 0; k--) { thr[k] = over; over *= 1.618033988749894848f; }
    const float hbDrive = (head_bmp * 0.1f) / overallscale, hbMix = head_bmp * 0.5f;
    int slewsing = (int)floorf(overallscale * 2.0f); if (slewsing < 2) slewsing = 2; if (slewsing > 32) slewsing = 32;
    const float hf = (((head_frq * head_frq) * 175.0f) + 25.0f) / s->rate;
    float qA[4], qB[4];
    ttCoef(qA, hf, 0.618033988749894848f);
    ttCoef(qB, hf * 0.9375f, 0.618033988749894848f);
    const float outGain = output * 2.0f;
    const float hbK = 0.0618f / sqrtf(overallscale);
    for (int c = 0; c < 2; c++) for (int j = 0; j < 2; j++) {
      if (fabsf(z.sA[c][j]) < 1e-30f) z.sA[c][j] = 0.0f;
      if (fabsf(z.sB[c][j]) < 1e-30f) z.sB[c][j] = 0.0f;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) io[c] = ttDubly2(io[c] * inGain, z.enc[c], z.encAvg[c], z.encComp[c], encF, 2.848f, 1.152f, dublyAmt);
      if (flutDepth > 0.0f) {
        if (z.gcount < 0 || z.gcount > 999) z.gcount = 999;
        for (int c = 0; c < 2; c++) {
          z.d[c][z.gcount] = io[c];
          int count = z.gcount;
          const float offset = flutDepth + (flutDepth * sinf(z.sweep[c]));
          z.sweep[c] += z.nextmax[c] * flutF;
          if (z.sweep[c] > 6.28318531f) {
            z.sweep[c] -= 6.28318531f;
            uint32_t& fp = z.fpd[c];
            const float fa = 0.24f + ((float)fp / 4294967295.0f * 0.74f);
            fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
            const float fb = 0.24f + ((float)fp / 4294967295.0f * 0.74f);
            const float other = sinf(z.sweep[1 - c] + z.nextmax[1 - c]);
            z.nextmax[c] = (fabsf(fa - other) < fabsf(fb - other)) ? fa : fb;
          }
          count += (int)floorf(offset);
          const float fr = offset - floorf(offset);
          const float* D = z.d[c];
          io[c] = (D[count - ((count > 999) ? 1000 : 0)] * (1.0f - fr)) + (D[count + 1 - ((count + 1 > 999) ? 1000 : 0)] * fr);
        }
        z.gcount--;
      }
      if (fabsf(bs) > 0.001f) for (int k = 0; k < 9; k++) for (int c = 0; c < 2; c++) {
        float& g = z.gs[k][c];
        if (under > 0.0f) {
          const float stuck = fabsf(io[c] - (g / 0.975f)) / under;
          if (stuck < 1.0f) io[c] = (io[c] * stuck) + ((g / 0.975f) * (1.0f - stuck));
        }
        if ((io[c] - g) > thr[k]) io[c] = g + thr[k];
        if (-(io[c] - g) > thr[k]) io[c] = g - thr[k];
        g = io[c] * 0.975f;
      }
      if (z.avgPos > 31) z.avgPos = 0;
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float ah = (1.0f - fabsf(v)) * (1.0f - fabsf(v)) * 0.012f;
        float h = z.hys[c] + (v * fabsf(v)); h = h > 0.011449f ? 0.011449f : (h < -0.011449f ? -0.011449f : h);
        z.hys[c] = h * 0.999f;
        v += z.hys[c] * ah;
        float dark = tt9Dark(z.av[c], v, slewsing, z.avgPos);
        float as = fabsf(z.lastDark[c] - v) * 0.12f * overallscale; if (as > 1.0f) as = 1.0f;
        as = 1.0f - (1.0f - as * 1.0f - as);   // upstream's, as written: twice the slew
        v = (v * (1.0f - as)) + (dark * as);
        z.lastDark[c] = dark;
        v = v > 2.305929007734908f ? 2.305929007734908f : (v < -2.305929007734908f ? -2.305929007734908f : v);
        const float a2 = v * v; float e = v * a2;
        v -= e / 6.0f; e *= a2; v += e / 69.0f; e *= a2; v -= e / 2530.08f; e *= a2; v += e / 224985.6f; e *= a2; v -= e / 9979200.0f;
        dark = tt9Dark(z.po[c], v, slewsing, z.avgPos);
        v = (v * (1.0f - as)) + (dark * as);
        float bump = 0.0f;
        if (hbMix > 0.0f) {
          z.hb[c] += v * hbDrive;
          z.hb[c] -= z.hb[c] * z.hb[c] * z.hb[c] * hbK;
          bump = ttBq(qB, z.sB[c], ttBq(qA, z.sA[c], z.hb[c]));
        }
        v += bump * hbMix;
        v = ttDubly2(v, z.dec[c], z.decAvg[c], z.decComp[c], decF, 2.628f, 1.372f, outlyAmt) * outGain;
        // ClipOnly3
        const float noise = 1.0f - (((float)z.fpd[c] / 4294967295.0f) * 0.076f);
        float& L = z.last[c];
        if (z.wasPos[c]) { if (v < L) L = (0.9085097f * noise) + (v * (1.0f - noise)); else L = 0.94f; }
        z.wasPos[c] = false;
        if (v > 0.9085097f) { z.wasPos[c] = true; v = (0.9085097f * noise) + (L * (1.0f - noise)); }
        if (z.wasNeg[c]) { if (v > L) L = (-0.9085097f * noise) + (v * (1.0f - noise)); else L = -0.94f; }
        z.wasNeg[c] = false;
        if (v < -0.9085097f) { z.wasNeg[c] = true; v = (-0.9085097f * noise) + (L * (1.0f - noise)); }
        float* S = z.slew[c]; float* I = z.inter[c];
        S[spacing * 2] = fabsf(L - v);
        for (int x = spacing * 2; x > 0; x--) S[x - 1] = S[x];
        I[spacing] = v; v = L;
        for (int x = spacing; x > 0; x--) I[x - 1] = I[x];
        L = I[0];
        if (z.wasPos[c] || z.wasNeg[c]) { for (int x = spacing; x > 0; x--) L += I[x]; L /= spacing; }
        float fs = 0.0f; for (int x = spacing * 2; x >= 0; x--) if (fs < S[x]) fs = S[x];
        const float pc = 0.94f / (1.0f + (fs * 1.3986013f));
        v = v > pc ? pc : (v < -pc ? -pc : v);
        io[c] = v;
        uint32_t& fp = z.fpd[c]; fp ^= fp << 13; fp ^= fp >> 17; fp ^= fp << 5;
      }
      z.avgPos++;
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
