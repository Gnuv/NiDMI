#pragma once
/* What a hand-written voice needs, without libm in the sample: on the card one powf or sinf costs ~1000 cycles.
 * Polynomials, single precision, each with its domain; the libm calls that remain (Adsr::set, Glide::time) run when a
 * setting changes, never per sample. A module that includes it reaches it as it does Module.h ("../VoiceKit.h"). */
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace kit {

static inline float clamp(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline float unit(float x) { return clamp(x, 0.0f, 1.0f); }
static inline int   option(float v, int n) { const int i = (int)(v + 0.5f); return i < 0 ? 0 : (i >= n ? n - 1 : i); }

/* 2^x, x within ±120 (relative error under 3e-7) */
static inline float exp2(float x) {
  x = clamp(x, -120.0f, 120.0f);
  const int32_t n = (int32_t)(x + (x >= 0.0f ? 0.5f : -0.5f));
  x -= (float)n;
  const float p = 1.0f + x * (0.693147181f + x * (0.240226507f + x * (0.0555041087f + x * (0.00961812911f
                + x * (0.00133335581f + x * 0.000154035304f)))));
  const uint32_t b = (uint32_t)(n + 127) << 23;
  float q; memcpy(&q, &b, 4);
  return p * q;
}
static inline float semitones(float n) { return exp2(n * (1.0f / 12.0f)); }
static inline float noteHz(float n) { return 440.0f * semitones(n - 69.0f); }
static inline float decibels(float d) { return exp2(d * 0.166096405f); }

/* sin(2πt), t within 0..1 (error under 3e-5) */
static inline float sinTurn(float t) {
  t = t < 0.25f ? t : (t < 0.75f ? 0.5f - t : t - 1.0f);                // folded to ±1/4 turn
  const float x = t * 6.28318531f, z = x * x;
  return x * (1.0f + z * (-0.16666667f + z * (0.0083333310f + z * (-0.00019840874f + z * 0.0000027525562f))));
}
/* tanh, x of any size: the 7/6 fraction, held at ±1 past 4.97 (error under 1e-4) */
static inline float tanhFast(float x) {
  if (x > 4.97f) return 1.0f;
  if (x < -4.97f) return -1.0f;
  const float z = x * x;
  return x * (135135.0f + z * (17325.0f + z * (378.0f + z))) / (135135.0f + z * (62370.0f + z * (3150.0f + z * 28.0f)));
}
/* tan(πf), f = frequency / rate within 0..0.47 */
static inline float tanPi(float f) {
  const float x = clamp(f, 0.0f, 0.47f) * 3.14159265f, z = x * x;
  return x * (945.0f - 105.0f * z + z * z) / (945.0f - 420.0f * z + 15.0f * z * z);
}
static inline float wrap(float p) { return p >= 1.0f ? p - 1.0f : p; }

/* The step of a saw or a pulse, rounded over the two samples about it: t the phase, dt its step. */
static inline float blep(float t, float dt, float inv) {
  if (t < dt) { t *= inv; return t + t - t * t - 1.0f; }
  if (t > 1.0f - dt) { t = (t - 1.0f) * inv; return t * t + t + t + 1.0f; }
  return 0.0f;
}

struct Noise {
  uint32_t s;
  void  seed(uint32_t v) { s = v | 1u; }
  float next() { s = s * 1664525u + 1013904223u; return (float)(int32_t)s * 4.65661287e-10f; }   // ±1
};

/* A setting on its way: one ramp a block, so that a dial turned does not step. `to` once a block, `next` a sample. */
struct Ramp {
  float v, d;
  void at(float x) { v = x; d = 0.0f; }
  void to(float x, float perFrame) { d = (x - v) * perFrame; }
  float next() { v += d; return v; }
};

/* Attack in a straight line, decay and release by exponentials (seconds: where they come within 1 %). */
struct Adsr {
  float v, up, dk, s, rk;
  uint8_t stage;                    // 0 idle, 1 attack, 2 decay and sustain, 3 release
  void clear() { v = 0.0f; stage = 0; }
  static float fall(float t, float rate) { return 1.0f - expf(-4.6f / (clamp(t, 0.0005f, 60.0f) * rate)); }
  void set(float a, float d, float sus, float r, float rate) {
    up = 1.0f / (clamp(a, 0.0005f, 60.0f) * rate); dk = fall(d, rate); s = sus; rk = fall(r, rate);
  }
  void gate(bool on) { if (on) stage = 1; else if (stage) stage = 3; }
  bool idle() const { return stage == 0; }
  float next() {
    if (stage == 1) { v += up; if (v >= 1.0f) { v = 1.0f; stage = 2; } }
    else if (stage == 2) v += (s - v) * dk;
    else if (stage == 3) { v += (-0.0001f - v) * rk; if (v <= 0.0f) { v = 0.0f; stage = 0; } }
    return v;
  }
};

/* A state-variable filter (the trapezoidal one): stable at any cutoff, whatever moves it. */
struct Svf {
  float a, b, lp, bp, hp;
  void clear() { a = b = lp = bp = hp = 0.0f; }
  void run(float x, float g, float k) {                                     // g = tanPi(f / rate), k = 1 / Q
    const float h = 1.0f / (1.0f + g * (g + k));
    hp = (x - (g + k) * a - b) * h; bp = g * hp + a; a = g * hp + bp; lp = g * bp + b; b = g * bp + lp;
  }
};

/* Twice too many samples made one: a half-band filter, two chains of all-passes (53 dB from 0.3 of the high rate —
 * the 8th-order one of musicdsp.org's « polyphase half-band », public domain). */
struct Half {
  float x[4], y[4];
  void clear() { for (int i = 0; i < 4; i++) x[i] = y[i] = 0.0f; }
  float pass(int i, float v, float k) { const float o = k * (v - y[i]) + x[i]; x[i] = v; y[i] = o; return o; }
  float down(float first, float second) {
    const float a = pass(1, pass(0, second, 0.12073211751675449f), 0.6632020224193995f);
    const float b = pass(3, pass(2, first, 0.3903621872345006f), 0.890786832653497f);
    return 0.5f * (a + b);
  }
};

/* The messages of an instrument that hears them itself (Module.h, MIDI_PARAM), taken apart. */
struct Midi { uint8_t kind, channel, a, b; };
static inline Midi midi(float v) { const uint32_t u = v > 0.0f ? (uint32_t)v : 0u; return {(uint8_t)(u >> 16 & 0xF0), (uint8_t)(u >> 16 & 15), (uint8_t)(u >> 8 & 127), (uint8_t)(u & 127)}; }

}  // namespace kit
