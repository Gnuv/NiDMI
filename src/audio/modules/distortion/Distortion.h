#pragma once
/* DISTORTION — ONE engine, nine ways to distort, the SAME knobs: Drive, a Character that each way names its own,
 * Tone, Output, Mix. Curves 0 to 5 and 7 are Airwindows' (Chris Johnson, MIT: LICENSE): Density, Drive, Spiral, Mojo and
 * Dyno, SingleEndedTriode, Fracture. The engines of those names stay, exact; here a curve has no memory, so that:
 *   - its LEVEL is worked out from the curve itself (makeup): turning Drive, or changing algorithm, does not make it
 *     louder — one compares timbres, not volumes;
 *   - the algorithm changes while it plays, by a 12 ms crossfade: a cue, a CC or a script may do it.
 * No libm on the audio path (CurveMath.h). */
#include <new>
#include "../Module.h"
#include "CurveMath.h"

struct Distortion {
  enum { P_ALGO, P_DRIVE, P_CHARACTER, P_TONE, P_OUTPUT, P_MIX, P_COUNT };
  enum { DENSITY, HARD, SPIRAL, MOJO, TUBE, CLASS_B, FUZZ, FOLD, HARMONICS, ALGOS };

  /* Everything a block ramps to. */
  struct Gains { float drive, chr, makeup, lo, hi, out, mix; };
  struct State {
    float p[P_COUNT], glide[P_COUNT];
    float rate, tiltK, dcK;
    int algo, from; float fade, fadeStep, fromMakeup;
    bool started;
    Gains g;
    float low[2], dcX[2], dcY[2];
  };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    State* s = new (mem) State();
    s->rate = (float)(sampleRate > 0 ? sampleRate : 48000);
    s->tiltK = 1.0f - expf(-6.2831853f * 900.0f / s->rate);
    s->dcK = 1.0f - 6.2831853f * 6.0f / s->rate;
    s->fadeStep = 1.0f / (0.012f * s->rate);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    for (int c = 0; c < 2; c++) s->low[c] = s->dcX[c] = s->dcY[c] = 0.0f;
    s->started = false; s->fade = 1.0f;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }

  /* One sample through one curve. x is already driven; c is the Character, 0..1. */
  static inline float shape(int algo, float x, float c) {
    using namespace curve;
    switch (algo) {
      case DENSITY: {                       // Density: a sine; Character: a second one, squarer
        const float y = sinHalf(clip(x, HALF_PI));
        return y + (sinHalf(y * HALF_PI) - y) * c;
      }
      case HARD: {                          // Drive: x − k·x³, clipped; Character: k to 0, a plain hard clip
        const float k = 0.36f * (1.0f - c); x = clip(x, 1.0f);
        return x * (1.0f - k * x * x) * (1.0f + 1.5625f * k);
      }
      case SPIRAL: {                        // Spiral: sin(x·|x|)/|x|, quiet sounds untouched; Character: towards Density
        const float v = clip(x, 1.25331414f), v2 = v * v, y = v * sinc2(v2 * v2);
        return y + (sinHalf(clip(x, HALF_PI)) - y) * c;
      }
      case MOJO: {                          // Mojo: sin(x·|x|^¼·π/2)/|x|^¼; Character: towards Dyno, |x|⁴
        const float v = clip(x, 1.0f), a = v * HALF_PI;
        const float mojo = a * sinc2(a * a * sqrtf(fabsf(v))) * 0.98765432f;
        const float d = clip(x, 1.0945f), d2 = d * d, d5 = d2 * d2 * d;
        return mojo + (d * sinc2(d5 * d5) * 1.1654321f - mojo) * c;
      }
      case TUBE: {                          // SingleEndedTriode: the sine off its centre; Character: how far off
        const float b = c * 1.1f;
        return sinHalf(clip(x + b, HALF_PI)) - sinHalf(b);
      }
      case CLASS_B: {                       // two halves that hardly meet: a quiet sound falls in the gap; Character: the gap
        const float gap = 0.02f + c * c * 0.4f, a = fabsf(x);
        return sinHalf(clip(x * a / (a + gap), HALF_PI));
      }
      case FUZZ: {                          // nearly a square; Character: the wave folded up, an octave higher
        const float v = clip(x * 2.0f, 1.0f), sq = v * (1.5f - 0.5f * v * v);
        const float a = fabsf(x);
        return sq + (2.0f * a / (a + 1.0f) - sq) * c * 0.9f;
      }
      case FOLD: {                          // Fracture: the wave turns back beyond the top; Character: how far down it goes
        const float t = 0.25f + 0.75f * c;
        if (x > HALF_PI) return sinAny(x) * t + (1.0f - t);
        if (x < -HALF_PI) return sinAny(x) * t - (1.0f - t);
        return sinHalf(x);
      }
      default: {                            // the third harmonic added, or the second (Character), as the level rises
        const float u = sinHalf(clip(x, HALF_PI)), u2 = u * u;
        const float odd = u * (3.0f - 4.0f * u2), even = 1.6f * (u2 - 0.5f * fabsf(u));
        return u + (odd + (even - odd) * c) * 0.5f * u2;
      }
    }
  }

  /* The gain that gives back the level that came in: the curve run on 16 values spread as a sound at −18 dB is
   * (a normal law, both signs), its own offset taken out. Checked by hardware/bench/dsp/one-engine.sh
   * of the app. */
  static float makeup(int algo, float drive, float c) {
    static constexpr float Q[8] = {0.0784f, 0.2372f, 0.4023f, 0.5791f, 0.7764f, 1.0100f, 1.3180f, 1.8627f};
    static constexpr float REF = 0.126f;
    float in = 0.0f, sum = 0.0f, sq = 0.0f;
    for (int i = 0; i < 8; i++) {
      const float x = Q[i] * REF, a = shape(algo, x * drive, c), b = shape(algo, -x * drive, c);
      in += 2.0f * x * x; sum += a + b; sq += a * a + b * b;
    }
    const float var = sq - sum * sum / 16.0f;
    const float g = sqrtf(in / (var + 1.0e-9f));
    return g > 8.0f ? 8.0f : g;
  }
  static inline float db(float v) { return expf(v * 0.115129255f); }

  static Gains target(const State* s, const float* v) {
    Gains g;
    g.drive = db(v[P_DRIVE] * 40.0f);                        // 0 to +40 dB
    g.chr = v[P_CHARACTER];
    g.makeup = makeup(s->algo, g.drive, g.chr);
    const float t = v[P_TONE] * 2.0f - 1.0f;                 // a balance around 900 Hz, nothing in the middle
    g.lo = db(t > 0.0f ? -9.0f * t : -3.0f * t); g.hi = db(t > 0.0f ? 6.0f * t : 18.0f * t);
    g.out = db(v[P_OUTPUT]); g.mix = v[P_MIX];
    return g;
  }

  static void compute(void* h, int frames, float** in, float** out) {
    State* s = static_cast<State*>(h);
    if (frames <= 0) return;
    int want = (int)(s->p[P_ALGO] + 0.5f); want = want < 0 ? 0 : (want >= ALGOS ? ALGOS - 1 : want);
    if (!s->started) {                                       // from silence: at once where the knobs are
      memcpy(s->glide, s->p, sizeof s->p);
      s->algo = s->from = want; s->fade = 1.0f; s->g = target(s, s->glide); s->fromMakeup = s->g.makeup; s->started = true;
    }
    const float k = (float)frames / ((float)frames + 0.015f * s->rate);     // knobs glide, 15 ms
    bool moves = false;
    for (int i = 1; i < P_COUNT; i++) {
      const float d = s->p[i] - s->glide[i];
      if (fabsf(d) < 1.0e-5f) s->glide[i] = s->p[i]; else s->glide[i] += d * k;
      if (d != 0.0f) moves = true;
    }
    Gains a = s->g;
    if (want != s->algo && s->fade >= 1.0f) {
      s->from = s->algo; s->algo = want; s->fade = 0.0f; s->fromMakeup = a.makeup;
      a.makeup = makeup(want, a.drive, a.chr); moves = true;
    }
    const Gains b = moves ? target(s, s->glide) : a;
    s->g = b;
    const float n = 1.0f / (float)frames;
    const Gains d = {(b.drive - a.drive) * n, (b.chr - a.chr) * n, (b.makeup - a.makeup) * n, (b.lo - a.lo) * n,
                     (b.hi - a.hi) * n, (b.out - a.out) * n, (b.mix - a.mix) * n};
    for (int i = 0; i < frames; i++) {
      a.drive += d.drive; a.chr += d.chr; a.makeup += d.makeup; a.lo += d.lo; a.hi += d.hi; a.out += d.out; a.mix += d.mix;
      const bool fading = s->fade < 1.0f;
      for (int c = 0; c < 2; c++) {
        const float dry = in[c][i], x = dry * a.drive;
        float y = shape(s->algo, x, a.chr) * a.makeup;
        if (fading) { const float o = shape(s->from, x, a.chr) * s->fromMakeup; y = o + (y - o) * s->fade; }
        const float hp = y - s->dcX[c] + s->dcK * s->dcY[c];               // an uneven curve leaves an offset
        s->dcX[c] = y; s->dcY[c] = fabsf(hp) < 1.0e-15f ? 0.0f : hp;
        s->low[c] += (hp - s->low[c]) * s->tiltK;
        if (fabsf(s->low[c]) < 1.0e-15f) s->low[c] = 0.0f;
        const float wet = (s->low[c] * a.lo + (hp - s->low[c]) * a.hi) * a.out;
        out[c][i] = dry + (wet - dry) * a.mix;
      }
      if (fading) s->fade += s->fadeStep;
    }
  }
};
