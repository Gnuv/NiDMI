#pragma once
/* The curves of `distortion`, without libm: on the card one sinf costs hundreds of cycles.
 * Polynomials, single precision; each says its domain. */
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace curve {

constexpr float HALF_PI = 1.57079633f;
static inline float clip(float x, float m) { return x > m ? m : (x < -m ? -m : x); }

/* sin(y)/y from y² : y within ±π/2 (error under 4e-6). x·sinc((x·m)²) is Airwindows' sin(x·m)/m, no division. */
static inline float sinc2(float y2) {
  return 1.0f + y2 * (-0.16666667f + y2 * (0.0083333310f + y2 * (-0.00019840874f + y2 * 0.0000027525562f)));
}
/* sine, x within ±π/2 */
static inline float sinHalf(float x) { return x * sinc2(x * x); }
/* sine of any x (a few thousand turns): folded back to ±π/2 */
static inline float sinAny(float x) {
  const float t = x * 0.318309886f;                                   // half turns
  const int32_t n = (int32_t)(t + (t >= 0.0f ? 0.5f : -0.5f));
  const float s = sinHalf(clip(x - (float)n * 3.14159265f, HALF_PI));
  return (n & 1) ? -s : s;
}
/* arcsine, x within ±1: a series below 0.5, the half-angle above (one square root, only when it is loud) */
static inline float asinSmall(float x) {
  const float z = x * x;
  return x * (1.0f + z * (0.16666667f + z * (0.075f + z * (0.044642857f + z * (0.030381944f + z * (0.022372159f
             + z * (0.017352764f + z * (0.01396484f + z * 0.024f))))))));
}
static inline float asinFast(float x) {
  const float a = fabsf(x);
  if (a <= 0.5f) return asinSmall(x);
  const float r = HALF_PI - 2.0f * asinSmall(sqrtf(a >= 1.0f ? 0.0f : (1.0f - a) * 0.5f));
  return x < 0.0f ? -r : r;
}
/* v^k, v in 0..1: by its bits, log2 then exp2 */
static inline float powUnit(float v, float k) {
  if (v < 1.0e-8f) return 0.0f;
  uint32_t b; memcpy(&b, &v, 4);
  int32_t e = (int32_t)(b >> 23) - 127;
  b = (b & 0x7FFFFFu) | 0x3F800000u;
  float m; memcpy(&m, &b, 4);
  if (m > 1.41421356f) { m *= 0.5f; e++; }
  const float s = (m - 1.0f) / (m + 1.0f), s2 = s * s;               // log2 by atanh
  const float l = (float)e + s * (2.88539008f + s2 * (0.961796694f + s2 * (0.577078017f + s2 * 0.412198583f)));
  float p = l * k;
  if (p < -120.0f) return 0.0f;
  const int32_t n = (int32_t)(p - 0.5f);                             // p <= 0
  p -= (float)n;
  const float f = 1.0f + p * (0.693147181f + p * (0.240226507f + p * (0.0555041087f + p * (0.00961812911f
                + p * (0.00133335581f + p * 0.000154035304f)))));
  const uint32_t w = (uint32_t)(n + 127) << 23;
  float q; memcpy(&q, &w, 4);
  return f * q;
}

}  // namespace curve
