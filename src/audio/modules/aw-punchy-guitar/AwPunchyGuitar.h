#pragma once
/* PUNCHYGUITAR (MESURES §426) — Airwindows' PunchyGuitar (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PunchyGuitar: PointyGuitar’s amp — golden-ratio band splits weighted by Presence/High/Mid/Low/Sub over up
 * to 16 driven poles — with a sine clip on each pole whose derivatives shape the attack; then the gate and
 * the speaker filters.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPunchyGuitar {
  enum { P_DRIVE, P_PRESENCE, P_HIGH, P_MID, P_LOW, P_SUB, P_H_SPEAKER, P_L_SPEAKER, P_GATE, P_OUTPUT, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float angS[2][16][9], angA[2][16][9]; float hP[2][37], hA[2][37], bP[2][37], bA[2][37]; bool wasNeg[2]; float zc[2]; float roller[2], gt[2]; float bip[2][16][8];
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
  static inline float pgtClip(float v, float* d) {
    // a sine soft clip, then the clipped part's derivatives (velocity, acceleration, jerk, snap) shape the gain
    const float delta = v;
    if (v > 1.5707963f) v = 1.5707963f; if (v < -1.5707963f) v = -1.5707963f;
    v = sinf(v);
    d[0] = delta - v;
    d[1] = d[4] - d[0]; d[4] = d[0];
    d[2] = d[5] - d[1]; d[5] = d[1];
    d[3] = d[6] - d[2]; d[6] = d[2];
    const float e = d[7] - d[3]; d[7] = d[3];
    return v * (1.0f + (fabsf(d[2]) * 0.0618f) - (fabsf(d[3]) * 0.05982f) + (fabsf(e) * 0.0206f));
  }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float drive = s->p[P_DRIVE]; (void)drive;
    const float presence = s->p[P_PRESENCE]; (void)presence;
    const float high = s->p[P_HIGH]; (void)high;
    const float mid = s->p[P_MID]; (void)mid;
    const float low = s->p[P_LOW]; (void)low;
    const float sub = s->p[P_SUB]; (void)sub;
    const float h_speaker = s->p[P_H_SPEAKER]; (void)h_speaker;
    const float l_speaker = s->p[P_L_SPEAKER]; (void)l_speaker;
    const float gate = s->p[P_GATE]; (void)gate;
    const float output = s->p[P_OUTPUT]; (void)output;
    const float dr = drive + 0.618033988749894f;
    float g[10];
    g[0] = sqrtf(presence * 2.0f); g[2] = sqrtf(high * 2.0f); g[4] = sqrtf(mid * 2.0f);
    g[6] = sqrtf(low * 2.0f); g[8] = sqrtf(sub * 2.0f);
    g[1] = (g[0] + g[2]) * 0.5f; g[3] = (g[2] + g[4]) * 0.5f; g[5] = (g[4] + g[6]) * 0.5f;
    g[7] = (g[6] + g[8]) * 0.5f; g[9] = g[8];
    int poles = (int)(dr * 10.0f); if (poles > 16) poles = 16;
    const float hF = powf(h_speaker, overallscale);
    const float lF = powf(l_speaker, overallscale + 3.0f);
    const float onth = ((gate * gate * gate) / 3.0f) + 0.00018f, offth = onth * 1.1f;
    const float release = 0.028331119964586f, absmax = 220.9f;
    const int nL = (int)ceilf(3.0f + (lF * 32.0f)), nH = (int)ceilf(3.0f + (hF * 32.0f));
    const float lDiv = 1.0f / (3.0f + (lF * 32.0f));
    for (int c = 0; c < 2; c++) for (int n = 0; n < 37; n++) {   // the speaker filters fade into denormals in silence
      if (fabsf(z.hP[c][n]) < 1e-30f) z.hP[c][n] = 0.0f; if (fabsf(z.hA[c][n]) < 1e-30f) z.hA[c][n] = 0.0f;
      if (fabsf(z.bP[c][n]) < 1e-30f) z.bP[c][n] = 0.0f; if (fabsf(z.bA[c][n]) < 1e-30f) z.bA[c][n] = 0.0f;
    }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        if (v > 0.0f) { if (z.wasNeg[c]) z.zc[c] = (float)(int)(absmax * 0.3f); z.wasNeg[c] = false; }
        else { z.zc[c] += 1.0f; z.wasNeg[c] = true; }
        if (z.zc[c] > absmax) z.zc[c] = (float)(int)absmax;
        float& ro = z.roller[c];
        if (z.gt[c] == 0.0f) {
          if (fabsf(v) > onth) { if (ro == 0.0f) ro = z.zc[c]; else ro -= release; }
          else ro -= release;
        } else {
          if (fabsf(v) > offth) { if (ro < z.zc[c]) ro = z.zc[c]; else ro -= release; }
          else ro -= release;
        }
        if (ro < 0.0f) ro = 0.0f;
        for (int x = 0; x < poles; x++) {
          float fr = 0.9f / overallscale;
          float band = v; v = 0.0f;
          float* S = z.angS[c][x]; float* A = z.angA[c][x];
          for (int y = 0; y < 9; y++) {
            A[y] = (A[y] * (1.0f - fr)) + ((band - S[y]) * fr);
            const float q = (S[y] + (A[y] * fr)) * (1.0f - fr);
            const float temp = band;
            band = q + (band * fr);
            S[y] = q + (band * fr);
            v += (temp - band) * g[y];
            fr *= 0.618033988749894f;
          }
          v += band * g[9];
          v *= dr;
          v = pgtClip(v, z.bip[c][x]);
        }
        if (ro < 1.0f) {
          z.gt[c] = ro;
          const float br = 1.0f - cosf(fabsf(v));
          v = v > 0.0f ? (v * z.gt[c]) + (br * (1.0f - z.gt[c])) : (v * z.gt[c]) - (br * (1.0f - z.gt[c]));
          if (z.gt[c] == 0.0f) v = 0.0f;
        } else z.gt[c] = 1.0f;
        float lo = v;
        for (int n = 0; n < nL; n++) {
          z.bA[c][n] = (z.bA[c][n] * (1.0f - lF)) + ((lo - z.bP[c][n]) * lF);
          const float q = (z.bP[c][n] + (z.bA[c][n] * lF)) * (1.0f - lF);
          lo = q + (lo * lF);
          z.bP[c][n] = q + (lo * lF);
          v -= lo * lDiv;
        }
        for (int n = 0; n < nH; n++) {
          z.hA[c][n] = (z.hA[c][n] * (1.0f - hF)) + ((v - z.hP[c][n]) * hF);
          const float q = (z.hP[c][n] + (z.hA[c][n] * hF)) * (1.0f - hF);
          v = q + (v * hF);
          z.hP[c][n] = q + (v * hF);
        }
        io[c] = v * output;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
