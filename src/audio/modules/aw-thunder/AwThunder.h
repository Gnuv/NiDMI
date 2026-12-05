#pragma once
/* THUNDER (MESURES §426) — Airwindows' Thunder (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: Thunder: a bass-protecting compressor — the lows of each side, and of their sum, are taken out by a gated
 * cubic-limited integrator, the rest is levelled by a linked vari-mu, then the lows come back modulated by the
 * sum’s own bass.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwThunder {
  enum { P_THUNDER, P_TRIM, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float coef, speed; float gate[2], ia[2], ib[2]; float am, bm, cm; bool init;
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
    const float thunder = s->p[P_THUNDER]; (void)thunder;
    const float trim = s->p[P_TRIM]; (void)trim;
    const float th = thunder * 0.4f;
    float threshold = 1.0f - (th * 2.0f);
    if (threshold < 0.01f) threshold = 0.01f;
    const float makeup = 1.0f / threshold;
    const float rb = 1.28f - th;
    const float rel = (rb * rb * rb * rb * rb * 32768.0f) / overallscale;
    const float fastest = sqrtf(rel);
    const float EQ = (0.0275f / s->rate) * 32000.0f;
    const float dcblock = EQ / 300.0f;
    const float basstrim = (0.01f / EQ) + 1.0f;
    if (!z.init) { z.speed = 10000.0f; z.coef = 1.0f; z.init = true; }
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l * makeup, r * makeup};
      float res[2];
      for (int c = 0; c < 2; c++) {
        const float v = io[c];
        if (z.gate[c] < fabsf(v)) z.gate[c] = v; else z.gate[c] -= dcblock;
        z.ia[c] += v * EQ * th;
        z.ia[c] -= z.ia[c] * z.ia[c] * z.ia[c] * EQ;
        if (z.ia[c] > z.gate[c]) z.ia[c] -= dcblock;
        if (z.ia[c] < -z.gate[c]) z.ia[c] += dcblock;
        z.ib[c] = (z.ib[c] * (1.0f - EQ)) + (z.ia[c] * basstrim * EQ);
        res[c] = z.ib[c];
      }
      z.am += (io[0] + io[1]) * EQ * th;
      z.am -= z.am * z.am * z.am * EQ;
      z.bm = (z.bm * (1.0f - EQ)) + (z.am * basstrim * EQ);
      z.cm = (z.cm * (1.0f - EQ)) + (z.bm * EQ);
      const float rm = fabsf(z.cm);
      io[0] -= z.ib[0] * th; io[1] -= z.ib[1] * th;
      float sense = fabsf(io[0]);
      if (fabsf(io[1]) > sense) sense = fabsf(io[1]);
      if (sense > threshold) {
        const float vary = threshold / sense;
        const float ma = sqrtf(fabsf(z.speed));
        z.coef = z.coef * (ma - 1.0f);
        z.coef += vary < threshold ? threshold : vary;
        z.coef /= ma;
      } else {
        z.coef = z.coef * ((z.speed * z.speed) - 1.0f);
        z.coef = (z.coef + 1.0f) / (z.speed * z.speed);
      }
      z.speed = ((z.speed * (z.speed - 1.0f)) + fabsf(sense * rel) + fastest) / z.speed;
      const float g = z.coef * z.coef;
      l = ((io[0] * g) + (res[0] * rm)) * trim;
      r = ((io[1] * g) + (res[1] * rm)) * trim;
      out[0][i] = l; out[1][i] = r;
    }
  }
};
