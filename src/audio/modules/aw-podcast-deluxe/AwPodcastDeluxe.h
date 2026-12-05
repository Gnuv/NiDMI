#pragma once
/* PODCASTDELUXE (MESURES §426) — Airwindows' PodcastDeluxe (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: PodcastDeluxe: five short allpasses in a row, each followed by a fast gain rider that pushes up and
 * snaps down, then a soft clip — a dense, forward broadcast voice; Boost sets how hard it rides.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwPodcastDeluxe {
  enum { P_BOOST, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float d[2][5][503]; float cmp[2][5]; float last[2]; int tap[5];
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
    for (int c = 0; c < 2; c++) for (int k = 0; k < 5; k++) z.cmp[c][k] = 2.0f; for (int k = 0; k < 5; k++) z.tap[k] = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float boost = s->p[P_BOOST]; (void)boost;
    const float compress = 1.0f + powf(boost * 0.8f, 2.0f);
    float sp[5]; sp[4] = 128.0f / powf(compress, 2.0f) * overallscale;
    sp[3] = sp[4] * 1.4f; sp[2] = sp[3] * 1.5f; sp[1] = sp[2] * 1.6f; sp[0] = sp[1] * 1.7f;
    static const float LEN[5] = {23.0f, 19.0f, 17.0f, 13.0f, 11.0f};
    int maxd[5];
    for (int k = 0; k < 5; k++) { maxd[k] = (int)(LEN[k] * overallscale); if (maxd[k] > 502) maxd[k] = 502; }
    const float oap = 0.618033988749894848204586f;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      for (int k = 0; k < 5; k++) {
        int at = z.tap[k] - 1;
        if (at < 0 || at > maxd[k]) at = maxd[k];
        for (int c = 0; c < 2; c++) {
          float* D = z.d[c][k];
          float x = io[c] - D[at] * oap;
          D[z.tap[k]] = x;
          x = x * oap + D[at];
          x *= z.cmp[c][k];
          float trig = fabsf(x) * 4.7f; if (trig > 4.7f) trig = 4.7f;
          trig = sinf(trig);
          if (trig < 0.0f) trig *= 8.0f;
          if (trig < -4.2f) trig = -4.2f;
          z.cmp[c][k] += trig / sp[k];
          if (z.cmp[c][k] > compress) z.cmp[c][k] = compress;
          io[c] = x;
        }
        z.tap[k]--; if (z.tap[k] < 0 || z.tap[k] > maxd[k]) z.tap[k] = maxd[k];
      }
      for (int c = 0; c < 2; c++) {
        float x = io[c];
        if (compress > 1.0f) x /= compress;
        float& ls = z.last[c];
        if (ls >= 0.999f) ls = (x < 0.999f) ? (0.545f + x * 0.435f) : 0.999f;
        if (ls <= -0.999f) ls = (x > -0.999f) ? (-0.545f + x * 0.435f) : -0.999f;
        if (x > 0.999f) x = (ls < 0.999f) ? (0.56f + ls * 0.435f) : 0.999f;
        if (x < -0.999f) x = (ls > -0.999f) ? (-0.56f + ls * 0.435f) : -0.999f;
        io[c] = x;
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
