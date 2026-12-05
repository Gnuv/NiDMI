#pragma once
/* GLITCHSHIFTER (MESURES §426) — Airwindows' GlitchShifter (Chris Johnson, MIT: LICENSE), as an EFFECT of the card: GlitchShifter: a pitch shifter that splices its delay tap at zero crossings, choosing the one that best
 * matches (Tighten biases the choice), with feedback — and the glitches when no crossing fits.
 * An EXTERNAL (Gaël 04/12). Ported by AIRWINDOWS_CATALOGUE §3: float, no fpd dither, overallscale on the card's rate. */
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

struct AwGlitchShifter {
  enum { P_NOTE, P_TRIM, P_TIGHTEN, P_FEEDBACK, P_DRY_WET, P_COUNT };
  struct State {
    float p[P_COUNT]; float rate;
    int32_t buf[2][112002]; int32_t offs[2][257], past[2][257], prv[2][257], thd[2][257], fth[2][257];
    int crosses[2], realz[2], since[2]; int32_t tmp[2], lt[2], tt[2], ft[2]; float pos[2]; bool splicing[2];
    float airPrev[2], airEven[2], airOdd[2]; int gcount, lastwidth; bool flip;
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
  static inline int gsWrap(int x, int w) { while (x < 0) x += w; while (x > w) x -= w; return x; }
  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    State& z = *s; (void)z;
    const float overallscale = s->rate / 44100.0f; (void)overallscale;
    const float note = s->p[P_NOTE]; (void)note;
    const float trim = s->p[P_TRIM]; (void)trim;
    const float tighten = s->p[P_TIGHTEN]; (void)tighten;
    const float feedback = s->p[P_FEEDBACK]; (void)feedback;
    const float dry_wet = s->p[P_DRY_WET]; (void)dry_wet;
    const int noteN = (int)(note * 24.999f) - 12;
    float speed = ((1.0f / 12.0f) * noteN) + ((trim * 2.0f) - 1.0f);
    if (speed < 0.0f) speed *= 0.5f;
    const int width = (int)(56000.0f - ((1.0f - powf(1.0f - tighten, 2.0f)) * 55994.0f));
    const float bias = powf(tighten, 3.0f);
    const float fbk = feedback / 1.5f;
    const float wet = dry_wet;
    for (int i = 0; i < frames; i++) {
      float l = in[0][i], r = in[1][i];
      if (fabsf(l) < 1.18e-23f) l = 1.18e-17f;   // upstream's denormal guard (its noise: a constant here)
      if (fabsf(r) < 1.18e-23f) r = 1.18e-17f;
      float io[2] = {l, r};
      const float dry[2] = {l, r};
      for (int c = 0; c < 2; c++) {
        float af = z.airPrev[c] - io[c];
        if (z.flip) { z.airEven[c] += af; z.airOdd[c] -= af; af = z.airEven[c]; }
        else { z.airOdd[c] += af; z.airEven[c] -= af; af = z.airOdd[c]; }
        z.airOdd[c] = (z.airOdd[c] - ((z.airOdd[c] - z.airEven[c]) / 256.0f)) / 1.0001f;
        z.airEven[c] = (z.airEven[c] - ((z.airEven[c] - z.airOdd[c]) / 256.0f)) / 1.0001f;
        z.airPrev[c] = io[c];
        io[c] += af;
      }
      z.flip = !z.flip;
      if (z.lastwidth != width) { z.crosses[0] = z.crosses[1] = 0; z.realz[0] = z.realz[1] = 0; z.lastwidth = width; }
      z.gcount++;
      if (z.gcount < 0 || z.gcount > width) z.gcount = 0;
      const int count = gsWrap(z.gcount, width), c1 = gsWrap(z.gcount - 1, width), c2 = gsWrap(z.gcount - 2, width);
      for (int c = 0; c < 2; c++) {
        int32_t* P = z.buf[c];
        P[count + width] = P[count] = (int32_t)((io[c] * 8388352.0f) + (float)z.lt[c] * fbk);
        if ((P[c1] > 0 && P[count] < 0) || (P[c1] < 0 && P[count] > 0)) {
          z.crosses[c]++; z.realz[c]++;
          if (z.crosses[c] > 256) z.crosses[c] = 0;
          if (z.realz[c] > 256) z.realz[c] = 256;
          z.offs[c][z.crosses[c]] = count; z.past[c][z.crosses[c]] = P[count];
          z.prv[c][z.crosses[c]] = P[c1]; z.thd[c][z.crosses[c]] = P[c2];
        }
        z.pos[c] -= speed;
        for (int edge = 0; edge < 2; edge++) {
          if (edge == 0 ? !(z.pos[c] > width) : !(z.pos[c] < 0.0f)) continue;
          if (z.realz[c] > 0) {
            float diff = 99999999.0f; int best = 0;
            for (int sc = z.realz[c] - 1; sc >= 0; sc--) {
              int s1 = sc + z.crosses[c]; if (s1 > 256) s1 -= 256;
              float hd = (float)((z.tmp[c] - z.past[c][s1]) + (z.lt[c] - z.prv[c][s1]) + (z.tt[c] - z.thd[c][s1]) + (z.ft[c] - z.fth[c][s1]));
              hd -= (float)sc * bias;
              if (hd < diff) { diff = hd; best = s1; }
            }
            z.pos[c] = (float)(z.offs[c][best] - z.since[c]);
          } else z.pos[c] += (edge == 0 ? -width : width);
          z.crosses[c] = 0; z.realz[c] = 0; z.splicing[c] = true;
        }
        const float fl = floorf(z.pos[c]), fr = z.pos[c] - fl;
        const int k = gsWrap(z.gcount - (int)fl, width);
        int32_t t = 0;
        t += (int32_t)(P[k] * (1.0f - fr));
        t += P[k + 1];
        t += (int32_t)(P[k + 2] * fr);
        t -= (int32_t)(((P[k] - P[k + 1]) - (P[k + 1] - P[k + 2])) / 50);
        t /= 2;
        if (abs(t) > 8388352) t = z.lt[c] + (z.lt[c] - z.tt[c]);
        z.since[c]++;
        if (z.since[c] < 0 || z.since[c] > width) z.since[c] = 0;
        if (z.splicing[c]) { t = (t + (z.lt[c] + (z.lt[c] - z.tt[c]))) / 2; z.splicing[c] = false; }
        if ((z.lt[c] > 0 && t < 0) || (z.lt[c] < 0 && t > 0)) z.since[c] = 0;
        z.tmp[c] = t;
        z.ft[c] = z.tt[c]; z.tt[c] = z.lt[c]; z.lt[c] = t;
        float v = (dry[c] * (1.0f - wet)) + (((float)t / 8388352.0f) * wet);
        io[c] = v > 4.0f ? 4.0f : (v < -4.0f ? -4.0f : v);
      }
      l = io[0]; r = io[1];
      out[0][i] = l; out[1][i] = r;
    }
  }
};
