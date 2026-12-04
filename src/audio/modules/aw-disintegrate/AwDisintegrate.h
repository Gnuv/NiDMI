#pragma once
/* DISINTEGRATE (MESURES §425) — Airwindows' Disintegrate (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: up to twenty layers of short delays whose length follows the level of what passes — the sound
 * crumbling into grains.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwDisintegrate {
  enum { P_TOP_DB, P_BUF, P_LAYERS, P_FILTER, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    float buf_[2][185][21], pos[2][21], posB[2][21], filt[2]; int xi[2][21]; float lastTop;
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
    for (int c = 0; c < 2; c++) for (int k = 0; k < 21; k++) z.xi[c][k] = 1;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float top_db = s->p[P_TOP_DB]; (void)top_db;
    const float buf = s->p[P_BUF]; (void)buf;
    const float layers = s->p[P_LAYERS]; (void)layers;
    const float filter = s->p[P_FILTER]; (void)filter;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const float refdB = 60.0f + (top_db * 80.0f);
    const float topdB = 0.000000064f * powf(10.0f, refdB / 20.0f) * overallscale;
    int dscBuf = (int)(buf * 179.0f) + 1;
    int nl = (int)(layers * 20.0f);
    float f = filter * filter;
    const float boost = 1.0f + (f / (nl + 1));
    if (f == 0.0f) f = 0.000001f;
    if (z.lastTop > 0.0f && z.lastTop != topdB) {
      const float k = topdB / z.lastTop;
      for (int c = 0; c < 2; c++) { for (int i = 0; i < 185; i++) for (int j = 0; j < 21; j++) z.buf_[c][i][j] *= k; z.filt[c] *= k; }
    }
    z.lastTop = topdB;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float x[2] = {l * topdB, r * topdB}; const float d[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        for (int k = 0; k < nl; k++) {
          x[c] *= boost;
          if (x[c] < -0.222f) x[c] = -0.222f; if (x[c] > 0.222f) x[c] = 0.222f;
          int& xi = z.xi[c][k]; if (xi < 0 || xi >= dscBuf) xi = 0;
          z.buf_[c][xi][k] = x[c];
          z.pos[c][k] *= (1.0f - f); z.pos[c][k] += z.posB[c][k] * f;
          z.posB[c][k] *= (1.0f - f); z.posB[c][k] += fabsf((x[c] * ((x[c] * 0.25f) - 0.5f)) * f);
          int dly = (int)floorf(z.pos[c][k] * dscBuf);
          const float fr = (z.pos[c][k] * dscBuf) - dly;
          int at = xi - dly; while (at < 0) at += dscBuf; if (at >= dscBuf) at %= dscBuf;
          x[c] = z.buf_[c][at][k] * (1.0f - fr);
          at = xi - dly - 1; while (at < 0) at += dscBuf; if (at >= dscBuf) at %= dscBuf;
          x[c] += z.buf_[c][at][k] * fr;
          xi++; if (xi >= dscBuf) xi = 0;
        }
        z.filt[c] *= f; z.filt[c] += x[c] * (1.0f - f); x[c] = z.filt[c];
        x[c] /= topdB;
        x[c] = x[c] * dry_wet + d[c] * (1.0f - dry_wet);
      }
      l = x[0]; r = x[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
