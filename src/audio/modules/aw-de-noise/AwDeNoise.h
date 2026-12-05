#pragma once
/* DENOISE (MESURES §426) — Airwindows' DeNoise (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: DeNoise: a six-band downward expander — the signal split by five cascaded « pear » lowpasses (one-pole with slew
 * memory, nine poles deep), each band gated by its own threshold with a level that opens fast and closes at
 * « Vitesse »; at Mélange 0 it lets out only what it removed (the clicks).
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDeNoise {
  enum { P_HIGH, P_HMID, P_MID, P_LMID, P_BASS, P_SUB, P_SPEED, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float ps[5][2][9][2]; float lev[2][6]; bool init;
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
    const float hmid = s->p[P_HMID]; (void)hmid;
    const float mid = s->p[P_MID]; (void)mid;
    const float lmid = s->p[P_LMID]; (void)lmid;
    const float bass = s->p[P_BASS]; (void)bass;
    const float sub = s->p[P_SUB]; (void)sub;
    const float speed = s->p[P_SPEED]; (void)speed;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    float th[6];
    const float tv[6] = {high, hmid, mid, lmid, bass, sub};
    for (int i = 0; i < 6; i++) { const float q = tv[i] * 0.25f; th[i] = q * q * q * q; }
    const float spd = (speed * speed * speed) / overallscale;
    const float ff = sqrtf(overallscale) + (overallscale * 0.5f);
    float fq[6];
    fq[0] = 1.0f;
    static constexpr float OFF[5] = {0.85f, 1.9f, 4.1f, 6.2f, 7.7f};
    for (int i = 0; i < 5; i++) fq[i + 1] = powf(0.564f, ff + OFF[i]);
    if (!z.init) { for (int c = 0; c < 2; c++) for (int i = 0; i < 6; i++) z.lev[c][i] = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float v = io[c];
        const float dry = v;
        float fig[6];
        for (int x = 0; x < 9; x++) {
          fig[0] = v;
          float prev = v;
          for (int k = 0; k < 5; k++) {
            float* st = z.ps[k][c][x];
            const float f = fq[k + 1];
            const float sl = ((prev - st[0]) + st[1]) * f * 0.5f;
            st[0] = (f * prev) + ((1.0f - f) * (st[0] + st[1]));
            st[1] = sl;
            fig[k + 1] = st[0];
            prev = st[0];
          }
          v -= fig[1];
          for (int k = 1; k < 5; k++) fig[k] -= fig[k + 1];
          z.lev[c][0] *= (1.0f - spd);
          z.lev[c][0] += fabsf(v) < th[0] ? 0.0f : spd * 2.0f;
          v *= z.lev[c][0] < 1.0f ? z.lev[c][0] : 1.0f;
          for (int k = 1; k < 6; k++) {
            z.lev[c][k] *= (1.0f - (spd * fq[k]));
            z.lev[c][k] += fabsf(fig[k]) < th[k] ? 0.0f : spd * 2.0f * fq[k];
            v += fig[k] * (z.lev[c][k] < 1.0f ? z.lev[c][k] : 1.0f);
          }
        }
        const float d = dry_wet == 0.0f ? v - dry : dry;
        io[c] = (v * dry_wet) + (d * (1.0f - dry_wet));
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
