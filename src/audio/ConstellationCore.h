#pragma once
/* THE CONSTELLATION (PROPOSITION_CHAMP_DE_CAPTURES.md §7 in the app repository): the instruments of a rack on a plane, each
 * with its AURA; where a note lands says WHO plays it, and how loud. Each instrument's own snapshot field is inscribed in
 * its aura and says HOW it sounds there.
 *
 * THE SAME KERNEL AS THE BROWSER'S, engines/card-modules/wam/constellation-core.js, where the law is told: a change here is a
 * change there, and `bash hardware/bench/snapshot-field/run.sh` (app repository) runs both on the same notes. The text is a
 * snapshot field's, whose "snapshots" are the auras. No Arduino, no allocation. */
#include "SnapshotFieldCore.h"

namespace Constellation {

using SnapshotField::Def;
using SnapshotField::Pt;
constexpr uint8_t AURAS_MAX = 8, SETTINGS_COUNT = 7;
constexpr float   TRACE = 0.02f, FLOOR = 0.012f, HALF = 0.9433981f;       // half the diagonal of a field, 1.6 x 1
/* module, inf, turn, link; then the rack's own, the same in each: fade, most, entry. */
constexpr SnapshotField::Setting SETTINGS[SETTINGS_COUNT] = {{0, 7, false}, {0, 1, false}, {0, 6.283185307f, false}, {0, 1, false}, {0, 1, false}, {2, 3, false}, {0, 1, false}};

struct Aura { float x, y, R, scale, c, s; uint8_t module; bool link; };
struct Rack { uint8_t n; uint8_t most; bool entry; float soft; Aura a[AURAS_MAX]; };

inline bool rackOf(const Def& d, Rack& r) {
  if (d.n != SETTINGS_COUNT) return false;
  auto real = [&](uint8_t k, uint8_t i) { return SnapshotField::realOf(d, i, d.snapshot[k].v[i]); };
  const float fade = real(0, 4);
  r.most = (uint8_t)real(0, 5); r.entry = real(0, 6) > 0.5f; r.soft = 0.6f * fade * fade;
  r.n = d.snapshots < AURAS_MAX ? d.snapshots : AURAS_MAX;
  for (uint8_t k = 0; k < r.n; k++) {
    Aura& a = r.a[k];
    const float t = real(k, 2);
    a.x = d.snapshot[k].x; a.y = d.snapshot[k].y;
    a.module = (uint8_t)real(k, 0); a.link = real(k, 3) > 0.5f;
    a.R = real(k, 1) * 0.5f * expf(2.0794415f * fade);
    if (a.R < 0.02f) a.R = 0.02f;
    a.scale = a.R / HALF; a.c = cosf(t); a.s = sinf(t);
  }
  return true;
}
inline void shares(const Rack& r, Pt p, float* o) {
  float t = 0, u = 0;
  uint8_t top = 0;
  for (uint8_t k = 0; k < r.n; k++) {
    const Aura& a = r.a[k];
    float d = sqrtf((p.x - a.x) * (p.x - a.x) + (p.y - a.y) * (p.y - a.y));
    if (!(d > 1e-4f)) d = 1e-4f;
    float e = a.R < d ? a.R / d : 1.0f;
    e *= e; e *= e; e *= e; e *= e;
    const float near = 1.0f / (d + r.soft) - 1.0f / (a.R + r.soft);
    t += o[k] = (near > 0 ? near : 0) + TRACE * e;
    if (o[k] > o[top]) top = k;
  }
  if (!(t > 0)) { for (uint8_t k = 0; k < r.n; k++) o[k] = k == top ? 1.0f : 0.0f; return; }
  for (uint8_t k = 0; k < r.n; k++) {
    float v = o[k] / t - FLOOR;
    const float least = k == top ? 1e-4f : 0.0f;
    u += o[k] = v > least ? v : least;
  }
  u = 1.0f / u;
  for (uint8_t k = 0; k < r.n; k++) o[k] *= u;
}
/* Who plays a note, a bit an aura. `chance`, 0..1: who comes with the strongest. */
inline uint8_t cast(const Rack& r, const float* o, float chance) {
  uint8_t m = 0, heard = 0, top = 0;
  for (uint8_t k = 0; k < r.n; k++) { if (o[k] > 0) { m |= (uint8_t)(1u << k); heard++; } if (o[k] > o[top]) top = k; }
  if (r.most > 2) return r.entry ? (uint8_t)((1u << r.n) - 1) : m;
  if (heard < 3) return m;
  float u = chance * (1.0f - o[top]);
  uint8_t last = top;
  for (uint8_t k = 0; k < r.n; k++) if (k != top && o[k] > 0) { last = k; if ((u -= o[k]) < 0) break; }
  return (uint8_t)(1u << top | 1u << last);
}
inline float sine(float x) { const float y = x * x; return x * (1.5707963f + y * (-0.6459640f + y * (0.0796926f - y * 0.0046418f))); }   // sin(pi/2 x), 0..1
/* Their gains, at equal power, among those of `m`; a note that has left them all keeps `was`. */
inline void gains(const Rack& r, const float* o, uint8_t m, float* g, int8_t was) {
  float t = 0, p = 0;
  for (uint8_t k = 0; k < r.n; k++) if (m >> k & 1) t += o[k];
  if (t < 1e-3f) { for (uint8_t k = 0; k < r.n; k++) g[k] = k == was ? 1.0f : 0.0f; return; }
  t = 1.0f / t;
  for (uint8_t k = 0; k < r.n; k++) { g[k] = m >> k & 1 ? sine(o[k] * t) : 0.0f; p += g[k] * g[k]; }
  p = 1.0f / sqrtf(p);
  for (uint8_t k = 0; k < r.n; k++) g[k] *= p;
}
/* The plane -> the field inside an aura. */
inline Pt inward(const Aura& a, Pt p) {
  const float x = (p.x - a.x) / a.scale, y = (p.y - a.y) / a.scale;
  return {SnapshotField::WIDE / 2 + x * a.c + y * a.s, 0.5f + y * a.c - x * a.s};
}

}  // namespace Constellation
