#pragma once
/* THE SNAPSHOT FIELD (PROPOSITION_CHAMP_DE_CAPTURES.md in the app repository): snapshots of an instrument's settings on a plane, and where
 * each note lands on it — so each note has ITS settings.
 *
 * THE SAME KERNEL AS THE BROWSER'S, engines/card-modules/wam/snapshot-field-core.js, where the text of a cue's `snapshotField=` is
 * described: a change here is a change there, and `bash hardware/bench/snapshot-field/run.sh` (app repository) runs both on the
 * same notes. No Arduino, no allocation: it is compiled on the computer by that bench.
 *
 * The cost is a few libm calls a note and a step (mille cycles each): felt() is called at the strike, then every STEP
 * blocks and only while something moves (awake). Times are seconds, in double: a cue may play for hours. */
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace SnapshotField {

constexpr uint8_t SNAPSHOTS_MAX = 16, PTS_MAX = 64, GOV_MAX = 40, LAYERS = 5;
constexpr float   WIDE = 1.6f, WEIGHT_MAX = 4.0f;

struct Setting { float lo, hi; bool oct; };          // a module's parameter, as the registry says it
struct Pt { float x = 0, y = 0; };
struct Snapshot { float x, y, size3; float v[GOV_MAX]; };
struct Spring { bool on; float force, w, z, peak; };

/* What is played, never changed once posted. */
struct Def {
  uint32_t block;
  uint8_t  n;                     // governed settings
  uint8_t  at[GOV_MAX];           // each one's index in the module
  char     flag[GOV_MAX];
  Setting  p[GOV_MAX];
  float    ratio[GOV_MAX];        // log(hi / lo) of a setting by octaves
  uint8_t  pmode, ploop, snapshots, path, masks;
  double   dur;                   // s, in double: the phase of a path is counted over hours
  Pt       home, key, vel;
  bool     keyOn, keyReg, velOn, hitOn, hitRound;
  float    hitR;
  Spring   spring[2];             // the place's, the note's
  float    half, round;           // a chosen fade between the snapshots: weight size³ / (d² + round)^half; 0: 1 / d³
  Pt       pts[PTS_MAX];
  Snapshot snapshot[SNAPSHOTS_MAX];
  float    range[LAYERS][GOV_MAX];
  uint8_t  automatic[GOV_MAX];    // a bit a layer: moved through the plane
  uint8_t  mask[GOV_MAX];         // the distinct ones
};

struct State {
  double   t0 = 0, T = 0;
  float    q[3] = {}, u[3] = {};
  bool     struck = false, hand = false;
  float    handX = 0, handY = 0;
  uint32_t hits = 0, turn = 0, seed = 1;
  float    lastX = 0, lastY = 0;
  uint8_t  mode = 0, loop = 0;                // the motion its clock counts (pace)
  double   dur = 1.0;
};
struct Note {
  double   at = 0;
  float    vel = 0;
  Pt       key, velo, hit, viaPt, push;
  bool     via = false, round = false;
  uint32_t serial = 0;
  float    by[2] = {};
};

inline float clampf(float x, float a = 0.0f, float b = 1.0f) { return x < a ? a : x > b ? b : x; }
inline bool isLive(char f) { return f == 'a' || f == 'i'; }

inline float normOf(const Def& d, uint8_t i, float v) {
  const Setting& s = d.p[i];
  if (s.oct) return v <= s.lo ? 0.0f : clampf(logf(v / s.lo) / d.ratio[i]);
  return clampf((v - s.lo) / (s.hi != s.lo ? s.hi - s.lo : 1.0f));
}
inline float realOf(const Def& d, uint8_t i, float n) {
  const Setting& s = d.p[i];
  const float v = s.oct ? s.lo * expf(d.ratio[i] * n) : s.lo + n * (s.hi - s.lo);
  return (d.flag[i] == 'o' || d.flag[i] == 'i' || d.flag[i] == 'j') ? floorf(v + 0.5f) : v;
}

// ── the text ──
inline int sixOf(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  return c == '-' ? 62 : c == '_' ? 63 : -1;
}
inline int rawOf(const char* s) { const int a = sixOf(s[0]), b = a < 0 ? -1 : sixOf(s[1]); return b < 0 ? -1 : a << 6 | b; }
inline float unitOf(const char* s) { const int r = rawOf(s); return (float)(r < 0 ? 0 : r) / 4095.0f; }
/* A plain decimal, no exponent: strtof is heavy and wants a terminator. */
inline const char* numOf(const char* s, const char* end, float& v, bool& ok) {
  bool neg = false, any = false;
  if (s < end && *s == '-') { neg = true; s++; }
  float x = 0, k = 0.1f;
  for (; s < end && *s >= '0' && *s <= '9'; s++) { x = x * 10 + (*s - '0'); any = true; }
  if (s < end && *s == '.') for (s++; s < end && *s >= '0' && *s <= '9'; s++, k *= 0.1f) { x += (*s - '0') * k; any = true; }
  if (!any || (s < end && *s != ':')) ok = false;
  v = neg ? -x : x;
  return s < end ? s + 1 : end;
}
inline float peakOf(float z) { const float q = sqrtf(1 - z * z); return expf(-z / q * atan2f(q, z)); }

/* `text` (len characters), of a module of `count` settings, into d. False: not a snapshot field of this module. */
#ifdef __XTENSA__
__attribute__((optimize("Os"), noinline))              // read once a cue: small rather than fast
#endif
inline bool decode(const char* text, uint32_t len, const Setting* params, uint8_t count, Def& d) {
  const char* f[7];
  uint8_t nf = 0;
  f[nf++] = text;
  const char* end = text + len;
  for (const char* c = text; c < end; c++) if (*c == '~') { if (nf > 5) return false; f[nf++] = c + 1; }
  if (nf != 6) return false;
  f[6] = end + 1;
  auto size = [&](uint8_t i) { return (uint32_t)(f[i + 1] - 1 - f[i]); };
  memset((void*)&d, 0, sizeof d);
  for (const char* c = f[0]; c < f[1] - 1; c++) { if (*c < '0' || *c > '9') return false; d.block = d.block * 10 + (*c - '0'); }
  if (size(1) != count) return false;
  for (uint8_t i = 0; i < count; i++) {
    const char k = f[1][i];
    if (k == '-') continue;
    if (d.n >= GOV_MAX || !strchr("asijo", k)) return false;
    d.at[d.n] = i; d.flag[d.n] = k; d.p[d.n] = params[i];
    if (d.p[d.n].oct && !(d.p[d.n].lo > 0 && d.p[d.n].hi > d.p[d.n].lo)) d.p[d.n].oct = false;
    d.ratio[d.n] = d.p[d.n].oct ? logf(d.p[d.n].hi / d.p[d.n].lo) : 0;
    d.n++;
  }
  float g[24];
  uint8_t ng = 0;
  bool ok = true;
  const char *c = f[2], *stop = f[3] - 1;
  while (ng < 24 && c < stop) c = numOf(c, stop, g[ng++], ok);
  if (!ok || c != stop || ng < 23) return false;
  if (ng == 24) { const float e = clampf(g[23]); d.half = 0.5f + 2 * (1 - e) * (1 - e); d.round = 0.09f * e * e * e * e; }
  d.pmode = (uint8_t)clampf(g[0], 0, 3); d.ploop = (uint8_t)clampf(g[1], 0, 2); d.dur = g[2] < 0.05f ? 0.05 : floor((double)g[2] * 1e4 + 0.5) / 1e4;
  d.home = {g[3], g[4]};
  d.keyOn = g[5] != 0; d.keyReg = g[6] != 0; d.key = {g[7], g[8]};
  d.velOn = g[9] != 0; d.vel = {g[10], g[11]};
  d.hitOn = g[12] != 0; d.hitRound = g[13] != 0; d.hitR = g[14];
  for (uint8_t k = 0; k < 2; k++) {
    Spring& s = d.spring[k];
    const float* v = g + 15 + 4 * k;
    s.on = v[0] != 0; s.force = v[1];
    s.w = 6.283185307f * 0.2f * powf(40.0f, clampf(v[2]));
    s.z = 0.025f + 0.95f * clampf(v[3]) * clampf(v[3]);
    if (s.z > 0.98f) s.z = 0.98f;
    s.peak = peakOf(s.z);
  }
  for (uint32_t i = 0; i + 3 < size(3) && d.path < PTS_MAX; i += 4) d.pts[d.path++] = {unitOf(f[3] + i) * WIDE, unitOf(f[3] + i + 2)};
  const uint32_t one = 6 + 2 * d.n;
  for (const char* a = f[4]; a < f[5] - 1 && d.snapshots < SNAPSHOTS_MAX;) {
    const char* b = a;
    while (b < f[5] - 1 && *b != '.') b++;
    if ((uint32_t)(b - a) == one) {
      Snapshot& k = d.snapshot[d.snapshots++];
      const float s = unitOf(a + 4) * WEIGHT_MAX;
      k.x = unitOf(a) * WIDE; k.y = unitOf(a + 2); k.size3 = s * s * s;
      for (uint8_t i = 0; i < d.n; i++) k.v[i] = unitOf(a + 6 + 2 * i);
    }
    a = b + 1;
  }
  if (!d.snapshots) return false;
  memset(d.automatic, 31, sizeof d.automatic);
  uint8_t l = 0;
  for (const char* a = f[5]; a < end && l < LAYERS; l++) {
    const char* b = a;
    while (b < end && *b != '.') b++;
    for (; a + 3 < b; a += 4) {
      const int k = rawOf(a);
      if (k < 0 || k >= d.n) continue;
      d.automatic[k] &= (uint8_t)~(1u << l);
      d.range[l][k] = (float)(rawOf(a + 2) - 2048) / 2047.0f;
    }
    a = b + 1;
  }
  for (uint8_t i = 0; i < d.n; i++) {
    uint8_t k = 0;
    while (k < d.masks && d.mask[k] != d.automatic[i]) k++;
    if (k == d.masks) d.mask[d.masks++] = d.automatic[i];
  }
  return true;
}

// ── chance ──
inline float rand01(State& s) { uint32_t a = s.seed ? s.seed : 1; a ^= a << 13; a ^= a >> 17; a ^= a << 5; s.seed = a; return (float)a / 4294967296.0f; }
inline float hash01(uint32_t n) { uint32_t a = (n + 11) * 2654435761u; a = (a ^ (a >> 15)) * 2246822519u; return (float)(a ^ (a >> 13)) / 4294967296.0f; }
inline float fracOf(double x) { return (float)(x - floor(x)); }
inline float turnSin(double x) { return sinf(6.283185307f * fracOf(x)); }

// ── the snapshots around a point ──
inline void weights(const Def& d, float x, float y, float* w) {
  float s = 0;
  for (uint8_t k = 0; k < d.snapshots; k++) {
    const float dx = x - d.snapshot[k].x, dy = y - d.snapshot[k].y, d2 = dx * dx + dy * dy;
    if (d.half > 0) { s += w[k] = d.snapshot[k].size3 * expf(-d.half * logf(d2 + d.round + 1e-6f)); continue; }   // a chosen fade
    if (d2 < 1e-6f) { for (uint8_t j = 0; j < d.snapshots; j++) w[j] = j == k ? 1.0f : 0.0f; return; }
    s += w[k] = d.snapshot[k].size3 / (d2 * sqrtf(d2));
  }
  if (!(s > 0)) { w[0] = 1; return; }
  const float r = 1.0f / s;
  for (uint8_t k = 0; k < d.snapshots; k++) w[k] *= r;
}
inline float blend(const Def& d, const float* w, uint8_t i) {
  if (d.flag[i] != 'o') { float v = 0; for (uint8_t k = 0; k < d.snapshots; k++) v += w[k] * d.snapshot[k].v[i]; return v; }
  float best = 0, top = -1;                // a choice has no in-between: a vote
  for (uint8_t k = 0; k < d.snapshots; k++) {
    float q = 0;
    for (uint8_t j = 0; j <= k; j++) if (d.snapshot[j].v[i] == d.snapshot[k].v[i]) q += w[j];
    if (q > top) { top = q; best = d.snapshot[k].v[i]; }
  }
  return best;
}

// ── the place ──
/* ITS CLOCK, each time the field is another one: a motion one starts begins at its beginning, whoever watches included; a turn made
 * longer or shorter leaves the place where it is. A place led by hand, or tried (3), leaves the motion where it was. */
inline void pace(const Def& d, State& s, double t) {
  if (d.pmode == 3) return;
  if (d.pmode != s.mode || d.ploop != s.loop) s.t0 = t;
  else if (d.dur != s.dur) s.t0 = t - (t - s.t0) * d.dur / s.dur;
  s.mode = d.pmode; s.loop = d.ploop; s.dur = d.dur;
}
inline Pt base(const Def& d, const State& s, double t) {
  if (s.hand) return {s.handX, s.handY};
  const double u = (t - s.t0) / d.dur;
  if (d.pmode == 1 && d.path > 1) {
    const float v = d.ploop == 2 ? clampf((float)u) : d.ploop == 1 ? 1.0f - fabsf(1.0f - 2.0f * fracOf(u * 0.5)) : fracOf(u);
    const float f = v * (d.path - 1);
    int i = (int)f;
    if (i > d.path - 2) i = d.path - 2;
    const Pt a = d.pts[i], b = d.pts[i + 1];
    return {a.x + (b.x - a.x) * (f - i), a.y + (b.y - a.y) * (f - i)};
  }
  if (d.pmode == 2) return {d.home.x + 0.2f * turnSin(u * 0.61) + 0.11f * turnSin(u * 1.43 + 0.1591549),
                            d.home.y + 0.15f * turnSin(u * 0.83 + 0.3183099) + 0.08f * turnSin(u * 1.71)};
  return d.home;
}

// ── the springs, in closed form: a damped oscillator, whatever the rate it is read at ──
constexpr float AXIS[3] = {1.0f, 1.23f, 1.0f};   // the two axes not quite in tune: the point turns; the third is the blow alone
constexpr float LONG = 60.0f;
inline void swing(float& q, float& u, float w, float z, float t) {
  const float m = w * sqrtf(1 - z * z), e = expf(-z * w * t), c = cosf(m * t), n = sinf(m * t), b = (u + z * w * q) / m;
  const float q1 = e * (q * c + b * n);
  u = e * ((b * m - z * w * q) * c - (q * m + z * w * b) * n);
  q = q1;
}
inline float spanOf(double dt) { return dt < 0 ? 0.0f : dt > LONG ? LONG : (float)dt; }
inline void springAt(const Def& d, const State& s, double t, float (&q)[3], float (&u)[3]) {
  const Spring& g = d.spring[0];
  for (uint8_t a = 0; a < 3; a++) { q[a] = s.q[a]; u[a] = s.u[a]; swing(q[a], u[a], g.w * AXIS[a], g.z, spanOf(t - s.T)); }
}
inline Pt sway(const float (&q)[3]) { const float k = 1.0f / sqrtf(1.0f + (q[0] * q[0] + q[1] * q[1]) / 0.49f); return {q[0] * k, q[1] * k}; }   // held under 0.7
inline float held(float x, float f) { if (f == 0) return 0; const float r = x / f, r2 = r * r, r4 = r2 * r2; return x / sqrtf(sqrtf(sqrtf(1.0f + r4 * r4))); }

// ── a note ──
inline Pt keyStep(const Def& d, uint8_t note) {
  if (d.keyReg) { const float f = clampf(((float)note - 60) / 18, -1.3f, 1.3f); return {d.key.x * f, d.key.y * f}; }
  const float r = sqrtf(d.key.x * d.key.x + d.key.y * d.key.y) * (0.55f + 0.45f * hash01(note + 500u)), a = hash01(note) * 6.283185307f;
  return {r * cosf(a), r * sinf(a)};
}
/* The place's spring, at q and u (0 before the first blow), pushed. */
inline void kick(const Def& d, State& s, const float (&q)[3], const float (&u)[3], Pt push, float vel, double t) {
  const float k = d.spring[0].force * d.spring[0].w;
  for (uint8_t a = 0; a < 3; a++) s.q[a] = q[a];
  s.u[0] = u[0] + push.x * k; s.u[1] = u[1] + push.y * k * AXIS[1]; s.u[2] = u[2] + vel * k;
  s.T = t; s.struck = true;
}
/* Where it lands, vel 0..1: its steps, and the place's spring struck. */
inline void land(const Def& d, State& s, Note& n, uint8_t note, float vel, double t) {
  n = Note();
  n.at = t; n.vel = vel; n.round = d.hitRound;
  Pt p = base(d, s, t);
  float q[3] = {}, u[3] = {};
  if (d.spring[0].on && s.struck) { springAt(d, s, t, q, u); const Pt w = sway(q); p.x += w.x; p.y += w.y; }
  if (d.keyOn) {
    n.key = keyStep(d, note); p.x += n.key.x; p.y += n.key.y;
    n.by[0] = d.keyReg ? clampf(((float)note - 60) / 24, -1, 1) : hash01(note + 900u) * 2 - 1;
  }
  const Pt k0 = p;
  if (d.velOn) { n.velo = {d.vel.x * vel, d.vel.y * vel}; n.by[1] = vel; p.x += n.velo.x; p.y += n.velo.y; }
  if (d.hitOn) {
    n.serial = ++s.hits;
    if (d.hitRound) {                        // the snapshots in the halo, each its turn
      auto into = [&](const Snapshot& c) { return (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y) <= d.hitR * d.hitR; };
      uint8_t near = 0;
      for (uint8_t k = 0; k < d.snapshots; k++) if (into(d.snapshot[k])) near++;
      if (near) {
        uint8_t k = (uint8_t)(s.turn++ % near);
        for (uint8_t i = 0; i < d.snapshots; i++) if (into(d.snapshot[i]) && !k--) { n.via = true; n.viaPt = {d.snapshot[i].x, d.snapshot[i].y}; break; }
        p = n.viaPt;
      }
    } else {                                 // a point of the halo: of three, the farthest from the last one
      float far = -1, bx = 0, by = 0;
      for (uint8_t k = 0; k < 3; k++) {
        const float a = rand01(s) * 6.283185307f, r = sqrtf(rand01(s)), qx = r * cosf(a), qy = r * sinf(a);
        const float e = (qx - s.lastX) * (qx - s.lastX) + (qy - s.lastY) * (qy - s.lastY);
        if (e > far) { far = e; bx = qx; by = qy; }
      }
      s.lastX = bx; s.lastY = by;
      n.hit = {bx * d.hitR, by * d.hitR};
      p.x += n.hit.x; p.y += n.hit.y;
    }
  }
  n.push = {p.x - k0.x, p.y - k0.y};
  if (d.spring[0].on) kick(d, s, q, u, n.push, vel, t);
}
/* AN EFFECT HAS NO NOTE OF ITS OWN: a note of its group only pushes its place, along the arrow of the velocity. */
inline void strike(const Def& d, State& s, float vel, double t) {
  if (!d.spring[0].on) return;
  float q[3] = {}, u[3] = {};
  if (s.struck) springAt(d, s, t, q, u);
  kick(d, s, q, u, {d.vel.x * vel, d.vel.y * vel}, vel, t);
}
/* What the note's own spring adds: x, y, and the blow alone (-1..1). */
inline void tremble(const Def& d, const Note& n, double t, float (&o)[3]) {
  const Spring& g = d.spring[1];
  const float p[3] = {n.push.x, n.push.y, n.vel}, since = spanOf(t - n.at);
  for (uint8_t a = 0; a < 3; a++) {
    o[a] = 0;
    if (!g.on || p[a] == 0) continue;
    float u = p[a] * g.force * g.w * AXIS[a];
    swing(o[a], u, g.w * AXIS[a], g.z, since);
  }
  o[2] /= g.peak;
}
/* The settings of a note at t, 0..1 each, into `out` (d.n of them). `onlyLive`: those taken at the strike are left.
 * `center`, 0..1 each, below 0 none: a setting A HAND HOLDS (a CC, an automation). It takes the place of the Place, for that
 * setting alone: what the layers move stays around it, whatever the snapshots say there. A choice is the value itself. */
inline void felt(const Def& d, const State& s, const Note& n, double t, float* out, bool onlyLive = false, const float* center = nullptr) {
  static const float TURN[4] = {-1.0f, 1.0f / 3, 1.0f, -1.0f / 3};
  const Pt b = base(d, s, t);
  float q[3] = {}, u[3], tr[3], w[SNAPSHOTS_MAX], w0[SNAPSHOTS_MAX];
  bool ready0 = false;                       // the snapshots weighed at the Place, only if a setting is held
  if (d.spring[0].on && s.struck) springAt(d, s, t, q, u);
  const Pt sw = sway(q);
  tremble(d, n, t, tr);
  const float by[LAYERS] = {n.by[0], n.by[1], 0, d.spring[0].on ? held(q[2] / d.spring[0].peak, d.spring[0].force) : 0, tr[2]};
  for (uint8_t k = 0; k < d.masks; k++) {
    const uint8_t m = d.mask[k];
    bool ready = false;                      // the snapshots weighed only if a setting asks
    for (uint8_t i = 0; i < d.n; i++) {
      if (d.automatic[i] != m || (onlyLive && !isLive(d.flag[i]))) continue;
      if (!ready) {
        Pt p;
        if (n.via && (m & 4)) p = n.viaPt;
        else {
          p = b;
          if (m & 1) { p.x += n.key.x;  p.y += n.key.y; }
          if (m & 2) { p.x += n.velo.x; p.y += n.velo.y; }
          if (m & 4) { p.x += n.hit.x;  p.y += n.hit.y; }
          if (m & 8) { p.x += sw.x;     p.y += sw.y; }
        }
        if (m & 16) { p.x += tr[0]; p.y += tr[1]; }
        weights(d, p.x, p.y, w);
        ready = true;
      }
      const bool held = center && center[i] >= 0;
      if (held && d.flag[i] == 'o') { out[i] = center[i]; continue; }
      float v = blend(d, w, i), add = 0;
      if (held) {
        if (!ready0) { weights(d, b.x, b.y, w0); ready0 = true; }
        v += center[i] - blend(d, w0, i);
      }
      if (d.flag[i] != 'o')
        for (uint8_t l = 0; l < LAYERS; l++) {
          const float r = d.range[l][i];
          if (r == 0) continue;
          add += r * (l != 2 ? by[l] : !n.serial ? 0 : n.round ? TURN[(n.serial + i) & 3] : hash01(n.serial + i * 131u) * 2 - 1);
        }
      out[i] = held || add != 0 ? clampf(v + add) : v;
    }
  }
}
/* Was governed setting i turned from `a` to `b`, the same field edited? A snapshot added, moved or chosen is not a turn. */
inline bool turned(const Def& a, const Def& b, uint8_t i) {
  if (a.n != b.n) return true;
  if (a.snapshots != b.snapshots) return false;
  for (uint8_t k = 0; k < a.snapshots; k++) if (a.snapshot[k].v[i] != b.snapshot[k].v[i]) return true;
  return false;
}
/* Where it is now (the announcement to the pages). */
inline Pt where(const Def& d, const State& s, const Note& n, double t) {
  Pt p = n.viaPt;
  if (!n.via) {
    p = base(d, s, t);
    if (d.spring[0].on && s.struck) { float q[3], u[3]; springAt(d, s, t, q, u); const Pt w = sway(q); p.x += w.x; p.y += w.y; }
    p.x += n.key.x + n.velo.x + n.hit.x; p.y += n.key.y + n.velo.y + n.hit.y;
  }
  float o[3];
  tremble(d, n, t, o);
  return {p.x + o[0], p.y + o[1]};
}
/* Does anything still move? No: a sounding note keeps its settings, and nothing is computed. */
inline bool awake(const Def& d, const State& s, const Note& n, double t) {
  if (s.hand || (d.pmode == 1 && d.path > 1) || d.pmode == 2) return true;
  return (d.spring[0].on && s.struck && (t - s.T) * d.spring[0].w * d.spring[0].z < 9) ||
         (d.spring[1].on && (t - n.at) * d.spring[1].w * d.spring[1].z < 9);
}

}  // namespace SnapshotField
