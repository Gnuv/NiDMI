#pragma once
/* STEREOENSEMBLE (MESURES §426) — Airwindows' StereoEnsemble (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: StereoEnsemble: twelve fixed delays (from about 30 to 170 ms, scaled by Depth), six per side at their own
 * levels — each right tap also carries the left tap before it — mixed against the dry, run at 44.1 kHz and
 * interpolated back up.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwStereoEnsemble {
  enum { P_DEPTH, P_FX_LEVEL, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[49584]; int one[12]; float refL[5], refR[5]; int cycle; bool init;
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
    const float depth = s->p[P_DEPTH]; (void)depth;
    const float fx_level = s->p[P_FX_LEVEL]; (void)fx_level;
    static const int OFF[12] = {0, 7491, 15024, 20813, 26560, 31401, 36272, 39391, 42480, 44693, 46916, 48253};
    static const float BASE[12] = {7481, 7523, 5779, 5737, 4831, 4861, 3109, 3079, 2203, 2213, 1327, 1321};
    static const float LEV[12] = {0.75f, 0.15f, 0.15f, 0.75f, 0.63f, 0.27f, 0.27f, 0.63f, 0.48f, 0.32f, 0.32f, 0.48f};
    int cycleEnd = (int)floorf(overallscale);
    if (cycleEnd < 1) cycleEnd = 1; if (cycleEnd > 4) cycleEnd = 4;
    if (z.cycle > cycleEnd - 1) z.cycle = cycleEnd - 1;
    const float delayfactor = 0.66f + (depth / 3.0f);
    const float dryG = 1.0f - (fx_level * 0.65f);
    int maxd[12];
    for (int k = 0; k < 12; k++) maxd[k] = (int)(BASE[k] * delayfactor);
    if (!z.init) { for (int k = 0; k < 12; k++) z.one[k] = 1; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      z.cycle++;
      if (z.cycle == cycleEnd) {
        float oL = 0.0f, oR = 0.0f, temp = 0.0f;
        for (int k = 0; k < 12; k++) {
          float* dl = z.d + OFF[k];
          dl[z.one[k]] = (k & 1) ? r : l;
          z.one[k]--; if (z.one[k] < 0 || z.one[k] > maxd[k]) z.one[k] = maxd[k];
          if (k & 1) { temp += dl[z.one[k]]; oR += temp * LEV[k]; }
          else { temp = dl[z.one[k]]; oL += temp * LEV[k]; }
        }
        const float vl = (oL * fx_level) + (l * dryG), vr = (oR * fx_level) + (r * dryG);
        float* R[2] = {z.refL, z.refR};
        const float v[2] = {vl, vr};
        for (int c = 0; c < 2; c++) {
          float* f = R[c];
          if (cycleEnd == 4) { f[0] = f[4]; f[2] = (f[0] + v[c]) / 2.0f; f[1] = (f[0] + f[2]) / 2.0f; f[3] = (f[2] + v[c]) / 2.0f; f[4] = v[c]; }
          if (cycleEnd == 3) { f[0] = f[3]; f[2] = (f[0] + f[0] + v[c]) / 3.0f; f[1] = (f[0] + v[c] + v[c]) / 3.0f; f[3] = v[c]; }
          if (cycleEnd == 2) { f[0] = f[2]; f[1] = (f[0] + v[c]) / 2.0f; f[2] = v[c]; }
          if (cycleEnd == 1) f[0] = v[c];
        }
        z.cycle = 0;
      }
      l = z.refL[z.cycle]; r = z.refR[z.cycle];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
