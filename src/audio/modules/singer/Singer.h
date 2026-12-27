#pragma once
/* SINGER — two voices of the Synthesis ToolKit (Perry R. Cook and Gary P. Scavone): VoicForm, twenty partials and a breath
 * through four formants that slide from one phoneme to the next, and FMVoices, where three carriers sit on the harmonics
 * nearest the formants. The same thirty-two phonemes serve both. */
#include "../Module.h"
#include "../Waveguide.h"
#include "Pulse.h"

struct Singer {
  enum { P_MODEL, P_PHONEME, P_SIZE, P_GLIDE, P_BREATH, P_INDEX, P_VIB, P_VIBRATE, P_WANDER, P_RISE, P_RELEASE, P_TUNE, P_VELOCITY, P_PRESSURE, P_BEND, P_BENDRANGE, P_COUNT };
  static constexpr int STEP = 32, PHONEMES = 32;
  struct Formant { float f, r, g, a1, a2, b0, b1, x1, x2, y1, y2; };
  struct State { Formant v[4]; wg::Slope breath; wg::Rate rate; kit::Noise noise;
    float phase, other[4], step, tilt, x1, p[P_COUNT], hz, struck, lfo, drift, driftTo, voiced, hissed; int until; bool on, idle, fresh; };
  static constexpr uint32_t bytes() { return sizeof(State); }

  static const float* phoneme(int i) {                       // four times a frequency, a radius at 44,1 kHz, decibels; then the voice and the breath
    static const float T[PHONEMES][14] = {
      {273.0f, 0.996f, 10.0f, 2086.0f, 0.945f, -16.0f, 2754.0f, 0.979f, -12.0f, 3270.0f, 0.440f, -17.0f, 1.0f, 0.0f},
      {385.0f, 0.987f, 10.0f, 2056.0f, 0.930f, -20.0f, 2587.0f, 0.890f, -20.0f, 3150.0f, 0.400f, -20.0f, 1.0f, 0.0f},
      {515.0f, 0.977f, 10.0f, 1805.0f, 0.810f, -10.0f, 2526.0f, 0.875f, -10.0f, 3103.0f, 0.400f, -13.0f, 1.0f, 0.0f},
      {773.0f, 0.950f, 10.0f, 1676.0f, 0.830f, -6.0f, 2380.0f, 0.880f, -20.0f, 3027.0f, 0.600f, -20.0f, 1.0f, 0.0f},
      {770.0f, 0.950f, 0.0f, 1153.0f, 0.970f, -9.0f, 2450.0f, 0.780f, -29.0f, 3140.0f, 0.800f, -39.0f, 1.0f, 0.0f},
      {637.0f, 0.910f, 0.0f, 895.0f, 0.900f, -3.0f, 2556.0f, 0.950f, -17.0f, 3070.0f, 0.910f, -20.0f, 1.0f, 0.0f},
      {637.0f, 0.910f, 0.0f, 895.0f, 0.900f, -3.0f, 2556.0f, 0.950f, -17.0f, 3070.0f, 0.910f, -20.0f, 1.0f, 0.0f},
      {561.0f, 0.965f, 0.0f, 1084.0f, 0.930f, -10.0f, 2541.0f, 0.930f, -15.0f, 3345.0f, 0.900f, -20.0f, 1.0f, 0.0f},
      {515.0f, 0.976f, 0.0f, 1031.0f, 0.950f, -3.0f, 2572.0f, 0.960f, -11.0f, 3345.0f, 0.960f, -20.0f, 1.0f, 0.0f},
      {349.0f, 0.986f, -10.0f, 918.0f, 0.940f, -20.0f, 2350.0f, 0.960f, -27.0f, 2731.0f, 0.950f, -33.0f, 1.0f, 0.0f},
      {394.0f, 0.959f, -10.0f, 1297.0f, 0.780f, -16.0f, 1441.0f, 0.980f, -16.0f, 2754.0f, 0.950f, -40.0f, 1.0f, 0.0f},
      {462.0f, 0.990f, 5.0f, 1200.0f, 0.640f, -10.0f, 2500.0f, 0.200f, -20.0f, 3000.0f, 0.100f, -30.0f, 1.0f, 0.0f},
      {265.0f, 0.987f, -10.0f, 1176.0f, 0.940f, -22.0f, 2352.0f, 0.970f, -20.0f, 3277.0f, 0.940f, -31.0f, 1.0f, 0.0f},
      {204.0f, 0.980f, -10.0f, 1570.0f, 0.940f, -15.0f, 2481.0f, 0.980f, -12.0f, 3133.0f, 0.800f, -30.0f, 1.0f, 0.0f},
      {204.0f, 0.980f, -10.0f, 1570.0f, 0.940f, -15.0f, 2481.0f, 0.980f, -12.0f, 3133.0f, 0.800f, -30.0f, 1.0f, 0.0f},
      {204.0f, 0.980f, -10.0f, 1570.0f, 0.940f, -15.0f, 2481.0f, 0.980f, -12.0f, 3133.0f, 0.800f, -30.0f, 1.0f, 0.0f},
      {1000.0f, 0.300f, 0.0f, 2800.0f, 0.860f, -10.0f, 7425.0f, 0.740f, 0.0f, 8140.0f, 0.860f, 0.0f, 0.0f, 0.7f},
      {0.0f, 0.000f, 0.0f, 2000.0f, 0.700f, -15.0f, 5257.0f, 0.750f, -3.0f, 7171.0f, 0.840f, 0.0f, 0.0f, 0.7f},
      {100.0f, 0.900f, 0.0f, 4000.0f, 0.500f, -20.0f, 5500.0f, 0.500f, -15.0f, 8000.0f, 0.400f, -20.0f, 0.0f, 0.7f},
      {2693.0f, 0.940f, 0.0f, 4000.0f, 0.720f, -10.0f, 6123.0f, 0.870f, -10.0f, 7755.0f, 0.750f, -18.0f, 0.0f, 0.7f},
      {1000.0f, 0.300f, -10.0f, 2800.0f, 0.860f, -10.0f, 7425.0f, 0.740f, 0.0f, 8140.0f, 0.860f, 0.0f, 0.0f, 0.7f},
      {273.0f, 0.996f, -40.0f, 2086.0f, 0.945f, -16.0f, 2754.0f, 0.979f, -12.0f, 3270.0f, 0.440f, -17.0f, 0.0f, 0.1f},
      {349.0f, 0.986f, -40.0f, 918.0f, 0.940f, -10.0f, 2350.0f, 0.960f, -17.0f, 2731.0f, 0.950f, -23.0f, 0.0f, 0.1f},
      {770.0f, 0.950f, -40.0f, 1153.0f, 0.970f, -3.0f, 2450.0f, 0.780f, -20.0f, 3140.0f, 0.800f, -32.0f, 0.0f, 0.1f},
      {2000.0f, 0.700f, -20.0f, 5257.0f, 0.750f, -15.0f, 7171.0f, 0.840f, -3.0f, 9000.0f, 0.900f, 0.0f, 1.0f, 0.1f},
      {100.0f, 0.900f, 0.0f, 4000.0f, 0.500f, -20.0f, 5500.0f, 0.500f, -15.0f, 8000.0f, 0.400f, -20.0f, 1.0f, 0.1f},
      {2693.0f, 0.940f, 0.0f, 4000.0f, 0.720f, -10.0f, 6123.0f, 0.870f, -10.0f, 7755.0f, 0.750f, -18.0f, 1.0f, 0.1f},
      {2693.0f, 0.940f, 0.0f, 4000.0f, 0.720f, -10.0f, 6123.0f, 0.870f, -10.0f, 7755.0f, 0.750f, -18.0f, 1.0f, 0.1f},
      {2000.0f, 0.700f, -20.0f, 5257.0f, 0.750f, -15.0f, 7171.0f, 0.840f, -3.0f, 9000.0f, 0.900f, 0.0f, 1.0f, 1.0f},
      {100.0f, 0.900f, 0.0f, 4000.0f, 0.500f, -20.0f, 5500.0f, 0.500f, -15.0f, 8000.0f, 0.400f, -20.0f, 1.0f, 1.0f},
      {2693.0f, 0.940f, 0.0f, 4000.0f, 0.720f, -10.0f, 6123.0f, 0.870f, -10.0f, 7755.0f, 0.750f, -18.0f, 1.0f, 1.0f},
      {2693.0f, 0.940f, 0.0f, 4000.0f, 0.720f, -10.0f, 6123.0f, 0.870f, -10.0f, 7755.0f, 0.750f, -18.0f, 1.0f, 1.0f},
    };
    return T[i];
  }

  static void* create(void* mem, int sampleRate, const Modules::Module& self) {
    if (!mem) return nullptr;
    memset(mem, 0, sizeof(State));
    State* s = static_cast<State*>(mem);
    s->rate.at(sampleRate);
    for (uint8_t i = 0; i < self.paramCount && i < P_COUNT; i++) s->p[i] = self.params[i].def;
    s->noise.seed(99);
    clear(s);
    return s;
  }
  static void clear(void* h) {
    State* s = static_cast<State*>(h);
    memset(s->v, 0, sizeof s->v); memset(s->other, 0, sizeof s->other);
    s->breath = {0.0f, 0.0f, 0.001f}; s->phase = s->tilt = s->x1 = s->lfo = s->drift = s->driftTo = 0.0f; s->step = 0.0f; s->until = 0;
    s->voiced = 1.0f; s->hissed = 0.0f; s->hz = 220.0f; s->struck = 0.8f; s->on = false; s->idle = s->fresh = true;
  }
  static void set(void* h, uint8_t i, float v) { if (i < P_COUNT) static_cast<State*>(h)->p[i] = v; }
  static void note(void* h, float freq, float gate, float gain) {
    State* s = static_cast<State*>(h);
    if (gate <= 0.0f || !(freq > 0.0f)) { s->on = false; return; }
    s->hz = freq; s->struck = 1.0f + (kit::unit(gain) - 1.0f) * s->p[P_VELOCITY];
    if (s->idle) s->fresh = true;
    s->on = true; s->idle = false;
  }
  static void compute(void* handle, int frames, float** /*in*/, float** out) {
    State* s = static_cast<State*>(handle);
    if (s->idle) { memset(out[0], 0, sizeof(float) * (size_t)frames); return; }
    for (int at = 0; at < frames; at += STEP) render(s, out[0] + at, frames - at < STEP ? frames - at : STEP);
  }
  static float turn(float x) { x -= (float)(int)x; return x < 0.0f ? x + 1.0f : x; }
  static float table(const int16_t* w, float x) {
    x *= 256.0f; const int i = (int)x; const float f = x - (float)i, a = (float)w[i & 255];
    return (1.0f / 32768.0f) * (a + f * ((float)w[(i + 1) & 255] - a));
  }

  static void render(State* s, float* o, int n) {
    const float* p = s->p;
    const float rate = s->rate.hz, inv = 1.0f / rate, a = kit::unit(s->struck + 0.5f * p[P_PRESSURE]);
    const float* ph = phoneme(kit::option(p[P_PHONEME], PHONEMES));
    /* STK's Modulate: a vibrato, and a wandering drawn again every 15 ms or so. */
    s->lfo += p[P_VIBRATE] * inv * (float)n; s->lfo -= (float)(int)s->lfo;
    if ((s->until -= n) <= 0) { s->until = (int)(0.015f * rate); s->driftTo = s->noise.next(); }
    s->drift += (s->driftTo - s->drift) * 0.05f;
    const float f = s->hz * kit::semitones(p[P_TUNE] + p[P_BEND] * p[P_BENDRANGE]) * (1.0f + 0.1f * p[P_VIB] * kit::sinTurn(s->lfo) + 0.1f * p[P_WANDER] * s->drift);
    const float to = kit::clamp(f * inv, 0.0f, 0.2f);
    if (s->fresh) s->step = to;
    const float ds = (to - s->step) / (float)n;
    /* The formants on their way: `glide` is the time they take, near enough. */
    const float near = s->fresh ? 1.0f : 1.0f - kit::exp2(-5.0f * (float)n * inv / (p[P_GLIDE] + 0.002f));
    const float voice = ph[12] * (1.0f - p[P_BREATH]), hiss = ph[13] + 2.0f * p[P_BREATH];
    s->voiced += near * (voice - s->voiced); s->hissed += near * (hiss - s->hissed);
    const bool fm = p[P_MODEL] > 0.5f;
    for (int k = 0; k < 4; k++) {
      Formant& v = s->v[k];
      v.f += near * (ph[3 * k] * p[P_SIZE] - v.f); v.r += near * (ph[3 * k + 1] - v.r); v.g += near * (ph[3 * k + 2] - v.g);
      if (fm) continue;
      const float r = v.r <= 0.0f ? 0.0f : 1.0f - (1.0f - v.r) * s->rate.k;
      v.a2 = r * r; v.a1 = -2.0f * r * kit::sinTurn(kit::wrap(0.25f + kit::clamp(v.f * inv, 0.0f, 0.49f))); v.b0 = (0.5f - 0.5f * v.a2) * kit::decibels(v.g);
    }
    s->fresh = false;
    s->breath.to = s->on ? a : 0.0f; s->breath.step = inv / ((s->on ? p[P_RISE] : p[P_RELEASE]) + 0.002f);

    if (!fm) {
      const float dull = 0.97f - 0.2f * a, loud = 1.3f * kit::clamp(0.55f + f * 0.0028f, 0.6f, 3.0f);   // fewer partials, higher: lifted
      for (int i = 0; i < n; i++) {
        const float e = s->breath.tick();
        s->step += ds; s->phase = kit::wrap(s->phase + s->step);
        const float x = s->voiced * e * table(PULSE, s->phase), z = (x + 0.9f * s->x1) * 0.5263158f; s->x1 = x;
        s->tilt = (1.0f - dull) * z + dull * s->tilt;
        const float in = s->tilt + 0.1f * s->hissed * e * s->noise.next();
        float y = 0.0f;
        for (Formant& v : s->v) { const float q = v.b0 * (in - v.x2) - v.a1 * v.y1 - v.a2 * v.y2; v.x2 = v.x1; v.x1 = in; v.y2 = v.y1; v.y1 = q; y += q; }
        o[i] = loud * y;
      }
    } else {
      /* Three carriers on the harmonics nearest the formants, all bent by one operator at the note's own pitch. */
      float r[3]; for (int k = 0; k < 3; k++) { r[k] = (float)(int)(s->v[k].f / (f > 1.0f ? f : 1.0f) + 0.5f); if (r[k] < 1.0f) r[k] = 1.0f; if (r[k] * s->step > 0.45f) r[k] = 0.0f; }
      const float index = kit::exp2(-9.9f * (1.0f - p[P_INDEX])), t0 = s->voiced, t1 = 0.6f * a * s->voiced, t2 = 0.4f * a * a * s->voiced;
      for (int i = 0; i < n; i++) {
        const float e = s->breath.tick();
        s->step += ds; s->phase = kit::wrap(s->phase + s->step);
        for (int k = 0; k < 3; k++) s->other[k] = kit::wrap(s->other[k] + r[k] * s->step);
        const float m = index * table(HALF_WAVE, s->phase);
        o[i] = 0.4f * e * (t0 * kit::sinTurn(turn(s->other[0] + m)) + t1 * kit::sinTurn(turn(s->other[1] + 1.1f * m)) + t2 * kit::sinTurn(turn(s->other[2] + 1.1f * m)) + 0.2f * s->hissed * s->noise.next());
      }
    }
    for (int i = 0; i < n; i++) o[i] = kit::clamp(o[i], -2.0f, 2.0f);
    if (!s->on && s->breath.v <= 0.0f) s->idle = true;
  }
};
