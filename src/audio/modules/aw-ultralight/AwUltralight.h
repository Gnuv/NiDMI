#pragma once
/* ULTRALIGHT (MESURES §417) — Airwindows' Ultralight (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a
 * room reverb in sixteen delay lines (6 to 68 ms, « a 166-seat club »), four allpass/combs then three Householder
 * mixes, run at 48 kHz whatever the rate (a point every 48 000/rate samples, interpolated between), and FastDistance's
 * averagers after it. An EXTERNAL (Gaël 04/12) — the PSRAM reverb test of AIRWINDOWS_CATALOGUE §3: ~93 KB of
 * lines, all in the state the card gives, as every module's.
 * Ported by AIRWINDOWS_CATALOGUE §3: float (it already was), no fpd dither; the lines and the averagers are arrays,
 * walked as upstream's unrolled code. Its knobs in their display units: RT60, furnishing and the two walls are
 * steps (0-9, 0-4), the predelay is in ms (upstream: (E·64)² samples at 48 kHz, 0 to 4 096). */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwUltralight {
  enum { P_RT60, P_FURNISH, P_SOLID, P_REFLECT, P_PREDELAY, P_DRY_WET, P_DISTANCE, P_COUNT };
  static constexpr int PREDELAY = 4097;
  static constexpr int STAGES = 52;
  static constexpr int D[16] = {92, 350, 926, 93, 78, 932, 936, 841, 933, 48, 867, 741, 119, 128, 217, 70};
  static constexpr int LINES = 92 + 350 + 926 + 93 + 78 + 932 + 936 + 841 + 933 + 48 + 867 + 741 + 119 + 128 + 217 + 70 + 16 * 5;

  struct Side {
    float z[PREDELAY + 5];
    float lines[LINES];
    float f[4], fh[4], fl[4];
    float firstAvg;
    float st[STAGES];
    float pointA, pointB;
  };
  struct State {
    float p[P_COUNT]; float rate;
    Side side[2];
    int at[16];                  // each line's start in lines[]
    int c[16];
    int cZ;
    int prevDistance;
    float pointCycle;
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    int at = 0;
    for (int k = 0; k < 16; k++) { s->at[k] = at; at += D[k] + 5; }
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    memset(s->side, 0, sizeof s->side);
    for (int k = 0; k < 16; k++) s->c[k] = 1;
    s->cZ = 1;
    s->prevDistance = 0;
    s->pointCycle = 0.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static inline int step(float v, int max) { int i = (int)lrintf(v); return i < 0 ? 0 : (i > max ? max : i); }

  /* One point of the reverb node for one side: upstream's body, its L and R being the same code. The counters
   * advance once per point, after both sides (advance()); node() only reads them. */
  static float node(State* s, Side& d, float x, float rtSixty, int furnish, int wallDns, int reflect) {
    float hh[4];
    for (int k = 0; k < 4; k++) {
      float* L = d.lines + s->at[k];
      const int dk = D[k];
      int c = s->c[k];
      if (furnish < 4 - k) {
        float h = x - L[(c + 1) - ((c + 1 > dk) ? dk + 1 : 0)] * 0.5f;
        h += d.f[k] * rtSixty; L[c] = h; h *= 0.5f;
        if (++c > dk) c = 0;
        hh[k] = h + L[c];
      } else {
        L[c] = x + d.f[k] * rtSixty;
        if (++c > dk) c = 0;
        hh[k] = L[c];
      }
    }
    for (int g = 1; g < 4; g++) {                    // E-H, I-L, M-P: a Householder mix into four lines each
      const float e = -(hh[0] + hh[1] + hh[2] + hh[3]);
      for (int k = 0; k < 4; k++) {
        const int n = g * 4 + k;
        float* L = d.lines + s->at[n];
        int c = s->c[n];
        L[c] = hh[k] * 2.0f + e;
        if (++c > D[n]) c = 0;
        hh[k] = L[c];
      }
    }
    const float e = -(hh[0] + hh[1] + hh[2] + hh[3]);
    for (int k = 0; k < 4; k++) d.f[k] = hh[k] * 2.0f + e;
    for (int k = reflect; k < 4; k++) { d.f[k] = (d.f[k] + d.fl[k]) * 0.5f; d.fl[k] = d.f[k]; }
    for (int k = wallDns; k < 4; k++) { d.fh[k] *= 0.5f; d.f[k] -= d.fh[k] * 0.0625f; d.fh[k] += d.f[k]; }
    return (hh[0] + hh[1] + hh[2] + hh[3]) * 0.0625f;
  }
  static void advance(State* s) {
    for (int k = 0; k < 16; k++) if (++s->c[k] > D[k]) s->c[k] = 0;
  }

  static float distance(State* s, Side& d, float x, int steps, float frac) {
    const float dry = x;
    x += d.firstAvg; x *= 0.5f; d.firstAvg = x;
    x = dry * (1.0f - frac) + x * frac;
    if (s->prevDistance < steps) for (int k = s->prevDistance; k < STAGES; k++) d.st[k] = x;
    for (int k = steps - 1; k >= 0; k--) { x += d.st[k]; x *= 0.5f; d.st[k] = x; }
    return x;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    const float pointDerez = 48000.0f / s->rate;
    const float rtSixty = 0.0625f - step(s->p[P_RT60], 9) * 0.003125f;
    const int furnish = 4 - step(s->p[P_FURNISH], 4);
    const int wallDns = step(s->p[P_SOLID], 4);
    const int reflect = step(s->p[P_REFLECT], 4);
    int preDlay = (int)(s->p[P_PREDELAY] * 48.0f);
    if (preDlay < 0) preDlay = 0; else if (preDlay > PREDELAY - 1) preDlay = PREDELAY - 1;
    const float wet = s->p[P_DRY_WET];
    const float g = s->p[P_DISTANCE] * 7.28f;
    float dist = g * g;
    int steps = (int)dist;
    if (steps > STAGES) steps = STAGES;
    dist -= (float)steps;
    Side& L = s->side[0];
    Side& R = s->side[1];
    for (int i = 0; i < frames; i++) {
      s->pointCycle += pointDerez;
      if (s->pointCycle > 0.9999999f) {
        const float dryL = in[0][i], dryR = in[1][i];
        L.z[s->cZ] = dryL; R.z[s->cZ] = dryR;
        if (++s->cZ > preDlay) s->cZ = 0;
        const float xl = L.z[s->cZ], xr = R.z[s->cZ];
        float l = node(s, L, xl, rtSixty, furnish, wallDns, reflect);   // both sides read the same counters,
        float r = node(s, R, xr, rtSixty, furnish, wallDns, reflect);   // advanced once after them
        advance(s);
        l = l * wet + dryL * (1.0f - wet);
        r = r * wet + dryR * (1.0f - wet);
        l = distance(s, L, l, steps, dist);
        r = distance(s, R, r, steps, dist);
        if (s->prevDistance < steps) s->prevDistance = steps;
        L.pointA = L.pointB; L.pointB = l;
        R.pointA = R.pointB; R.pointB = r;
        s->pointCycle = 0.0f;
      }
      out[0][i] = L.pointA + (L.pointB - L.pointA) * s->pointCycle;
      out[1][i] = R.pointA + (R.pointB - R.pointA) * s->pointCycle;
    }
  }
};
