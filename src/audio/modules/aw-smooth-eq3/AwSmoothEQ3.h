#pragma once
/* SMOOTHEQ3 (MESURES §421) — Airwindows' SmoothEQ3 (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: a three-band EQ (crossovers 200 Hz and 4 kHz): a Bessel split, the gains, then a one-pole split
 * and the gains again — no ringing, whatever the setting.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwSmoothEQ3 {
  enum { P_HIGH, P_MID, P_BASS, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float hs[2][2], ls[2][2]; float hiir[2], liir[2];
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
    const float high = s->p[P_HIGH]; (void)high;
    const float mid = s->p[P_MID]; (void)mid;
    const float bass = s->p[P_BASS]; (void)bass;
    float tg = (high - 0.5f) * 2.0f; tg = 1.0f + tg * fabsf(tg) * fabsf(tg);
    float mg = (mid - 0.5f) * 2.0f;  mg = 1.0f + mg * fabsf(mg) * fabsf(mg);
    float bg = (bass - 0.5f) * 2.0f; bg = 1.0f + bg * fabsf(bg) * fabsf(bg);
    const float sr = (float)s->rate;
    float K = 2.0f - cosf(6.2831853f * 4000.0f / sr);
    const float highCoef = -sqrtf(K * K - 1.0f) + K;
    K = 2.0f - cosf(6.2831853f * 200.0f / sr);
    const float lowCoef = -sqrtf(K * K - 1.0f) + K;
    float hc[5], lc[5];
    K = tanf(3.14159265f * 4000.0f / sr); float norm = 1.0f / (1.0f + K + K * K);
    hc[0] = K * K * norm; hc[1] = 2.0f * hc[0]; hc[2] = hc[0]; hc[3] = 2.0f * (K * K - 1.0f) * norm; hc[4] = (1.0f - K + K * K) * norm;
    K = tanf(3.14159265f * 200.0f / sr); norm = 1.0f / (1.0f + K + K * K);
    lc[0] = K * K * norm; lc[1] = 2.0f * lc[0]; lc[2] = lc[0]; lc[3] = 2.0f * (K * K - 1.0f) * norm; lc[4] = (1.0f - K + K * K) * norm;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l, r};
      for (int ch = 0; ch < 2; ch++) {
        float tr = x[ch];
        float o = tr * hc[0] + z.hs[ch][0];
        z.hs[ch][0] = tr * hc[1] - o * hc[3] + z.hs[ch][1];
        z.hs[ch][1] = tr * hc[2] - o * hc[4];
        float md = o; tr -= md;
        o = md * lc[0] + z.ls[ch][0];
        z.ls[ch][0] = md * lc[1] - o * lc[3] + z.ls[ch][1];
        z.ls[ch][1] = md * lc[2] - o * lc[4];
        float bs = o; md -= bs;
        tr = bs * bg + md * mg + tr * tg;
        z.hiir[ch] = z.hiir[ch] * highCoef + tr * (1.0f - highCoef);
        md = z.hiir[ch]; tr -= md;
        z.liir[ch] = z.liir[ch] * lowCoef + md * (1.0f - lowCoef);
        bs = z.liir[ch]; md -= bs;
        x[ch] = bs * bg + md * mg + tr * tg;
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
