#pragma once
/* CHAMBER2 (MESURES §426) — Airwindows' Chamber2 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Chamber2: a reverb chamber — a short predelay, then three stages of four Householder-mixed delay lines whose
 * lengths shrink by « echo » (Thick: from equal lengths to the golden ratio), the last feeding the first through
 * a smoothing of its own (two of the four crossed between sides), run at 44.1 kHz and interpolated back up.
 * Wet adds the reverb over the dry (both full at 0.5).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwChamber2 {
  enum { P_DELAY, P_REGEN, P_THICK, P_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float a[2][118812]; float m[2][101]; int cnt[12]; int cm; float fb[2][4], prev[2][4]; float ref[2][9]; int cycle; bool init;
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
    const float delay = s->p[P_DELAY]; (void)delay;
    const float regen = s->p[P_REGEN]; (void)regen;
    const float thick = s->p[P_THICK]; (void)thick;
    const float wet = s->p[P_WET]; (void)wet;
    static const int OFF[12] = {0, 9901, 19802, 29703, 39604, 49505, 59406, 69307, 79208, 89109, 99010, 108911};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float size = (delay * 0.9f) + 0.1f;
    const float ir = 1.0f - regen;
    const float rgn = (1.0f - (ir * ir)) * 0.123f;
    const float echo = 0.6180339887498948f + ((1.0f - 0.6180339887498948f) * (1.0f - thick));
    const float interpolate = (1.0f - echo) * 0.381966011250105f;
    float wt = wet * 2.0f, dry = 2.0f - wt;
    if (wt > 1.0f) wt = 1.0f; if (dry > 1.0f) dry = 1.0f;
    const int delayM = (int)sqrtf(9900.0f * size);
    int dl[12];
    dl[8] = (int)(9900.0f * size);
    static const int CH[11] = {9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};
    int prevd = dl[8];
    for (int k = 0; k < 11; k++) { dl[CH[k]] = (int)(prevd * echo); prevd = dl[CH[k]]; }
    if (!z.init) { for (int k = 0; k < 12; k++) z.cnt[k] = 1; z.cm = 1; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      float x[2] = {l, r};
      z.cycle++;
      if (z.cycle == cycleEnd) {
        float o[2][4];
        for (int c = 0; c < 2; c++) z.m[c][z.cm] = x[c];
        z.cm++; if (z.cm < 0 || z.cm > delayM) z.cm = 0;
        for (int c = 0; c < 2; c++) x[c] = z.m[c][z.cm];
        for (int c = 0; c < 2; c++)
          for (int k = 0; k < 4; k++) {
            z.fb[c][k] = (z.fb[c][k] * (1.0f - interpolate)) + (z.prev[c][k] * interpolate);
            z.prev[c][k] = z.fb[c][k];
            z.a[c][OFF[k] + z.cnt[k]] = x[c] + (z.fb[c][k] * rgn);
          }
        for (int st = 0; st < 3; st++) {
          const int b = st * 4;
          for (int k = 0; k < 4; k++) { z.cnt[b + k]++; if (z.cnt[b + k] < 0 || z.cnt[b + k] > dl[b + k]) z.cnt[b + k] = 0; }
          for (int c = 0; c < 2; c++) {
            for (int k = 0; k < 4; k++) o[c][k] = z.a[c][OFF[b + k] + z.cnt[b + k]];
            const float sum = o[c][0] + o[c][1] + o[c][2] + o[c][3];
            for (int k = 0; k < 4; k++) {
              const float h = o[c][k] - (sum - o[c][k]);
              if (st < 2) z.a[c][OFF[b + 4 + k] + z.cnt[b + 4 + k]] = h; else z.fb[(k & 1) ? c : 1 - c][k] = h;
            }
          }
        }
        for (int c = 0; c < 2; c++) {
          const float v = (o[c][0] + o[c][1] + o[c][2] + o[c][3]) / 8.0f;
          float* f = z.ref[c];
          if (cycleEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v) / 2.0f; f[4] = v; }
          if (cycleEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v) / 3.0f; f[1] = (f[0] + v + v) / 3.0f; f[3] = v; }
          if (cycleEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v) / 2.0f; f[2] = v; }
          if (cycleEnd == 1) f[0] = v;
        }
        z.cycle = 0;
      }
      for (int c = 0; c < 2; c++) {
        float* f = z.ref[c];
        float v = f[z.cycle];
        if (cycleEnd >= 4) { f[8] = v; v = (v + f[7]) * 0.5f; f[7] = f[8]; }
        if (cycleEnd >= 3) { f[8] = v; v = (v + f[6]) * 0.5f; f[6] = f[8]; }
        if (cycleEnd >= 2) { f[8] = v; v = (v + f[5]) * 0.5f; f[5] = f[8]; }
        io[c] = (v * wt) + (io[c] * dry);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
