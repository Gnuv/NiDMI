#pragma once
/* THE SNAPSHOT FIELDS OF THE BLOCKS (SnapshotFieldCore.h is the kernel): what the instruments (Instruments.cpp) and the effects
 * (Effects.cpp) share around it — the definition a set or a chain holds by pointer, its place in a pool, its text on the
 * cue line, and the settings a CC or an automation holds. */
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "SnapshotFieldCore.h"
#include "PsramArray.h"
#include "modules/Module.h"

/* What the audio task does not run each block, in a file compiled at -O3: at -Os, a fifth of the size. */
#define NIDMI_COLD __attribute__((optimize("Os"), noinline))

namespace SnapshotFields {

/* Never changed once posted, held by pointer: a set stays short to copy under the mux. In a pool of PSRAM blocks, never
 * freed: one is written again when no set, posted or running, holds it. */
struct Def {
  SnapshotField::Def d;
};

constexpr uint8_t STEP = 4;                 // blocks: the settings are asked every 10 ms, glided in between
constexpr float   HAND_GLIDE = 0.12f;       // a block: a CC's 128 steps, over ~20 ms

/* A place of `pool` that `used` does not hold; null: no PSRAM left. Under the writers' lock of who owns the pool. */
template <uint8_t N, typename Used>
inline Def* freeOne(Def* (&pool)[N], Used used) {
  for (Def*& p : pool) {
    if (!p) return p = static_cast<Def*>(heap_caps_malloc(sizeof(Def), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!used(p)) return p;
  }
  return nullptr;
}

/* `snapshotField=<block>~…,…`: each text, f(block, text, length). Read in place — it may be some KB, and a String under 4 KB is
 * internal RAM. */
template <typename F>
inline void each(const String& params, F f, const char* KEY = "snapshotField=") {
  const size_t K = strlen(KEY);
  for (const char* t = params.c_str(); t && *t;) {
    while (*t == ' ') t++;
    const char* end = strchr(t, ';');
    if (!end) end = t + strlen(t);
    if (!strncmp(t, KEY, K))
      for (const char* a = t + K; a < end;) {
        const char* b = a;
        while (b < end && *b != ',') b++;
        f((uint32_t)strtoul(a, nullptr, 10), a, (uint32_t)(b - a));
        a = b + 1;
      }
    t = *end ? end + 1 : end;
  }
}
/* A text into `s`, for a block of module `m`. Under the writers' lock of `OWNER`. */
template <uint8_t OWNER>
inline bool read(Def* s, const char* text, uint32_t len, const Modules::Module* m) {
  static SnapshotField::Setting (&q)[Modules::PARAMS_MAX] = psramArray<SnapshotField::Setting, Modules::PARAMS_MAX>();
  for (uint8_t k = 0; k < m->paramCount; k++) q[k] = {m->params[k].lo, m->params[k].hi, m->params[k].octaves};
  return s && SnapshotField::decode(text, len, q, m->paramCount, s->d);
}

inline bool governs(const Def* s, uint8_t k) {
  for (uint8_t i = 0; s && i < s->d.n; i++) if (s->d.at[i] == k) return true;
  return false;
}
/* THE SETTINGS A HAND HOLDS (a CC learnt, an automation: setParam): a bit each in the block's entry, their value in its `p`.
 * The kernel turns the notes around them. For `felt`, in `c` (GOV_MAX of them); null: none is held. */
static_assert(Modules::PARAMS_MAX <= 64, "a bit a setting");
inline const float* centers(const SnapshotField::Def& d, const float* p, uint64_t held, float* c) {
  if (!held) return nullptr;
  for (uint8_t i = 0; i < d.n; i++) c[i] = held >> d.at[i] & 1 ? SnapshotField::normOf(d, i, p[d.at[i]]) : -1.0f;
  return c;
}
/* They stay while their block is edited, until one turns them there: `was` and `x`, the entries before and now. */
template <typename E>
inline void keepHeld(const E& was, E& x) {
  if (!was.held || !was.snapshotField || !x.snapshotField) return;
  const SnapshotField::Def &a = was.snapshotField->d, &b = x.snapshotField->d;
  for (uint8_t i = 0; i < b.n; i++) {
    const uint8_t k = b.at[i];
    if (!(was.held >> k & 1) || SnapshotField::turned(a, b, i)) continue;
    x.held |= 1ull << k;
    x.p[k] = was.p[k];
  }
}
/* One of them, for the app (NIDMI_HELD): its place in the module's settings, its value. */
struct Held { uint32_t bloc; uint8_t param; float value; };
template <typename E>
inline uint8_t heldOf(const E& x, Held* out, uint8_t max) {
  uint8_t n = 0;
  if (x.held && x.snapshotField)
    for (uint8_t i = 0; i < x.snapshotField->d.n && n < max; i++) {
      const uint8_t k = x.snapshotField->d.at[i];
      if (x.held >> k & 1) out[n++] = {x.bloc, k, x.p[k]};
    }
  return n;
}

/* The place held live: `<prefix>x` (0..1.6), `<prefix>y` (0..1) — 1, 2; 0 another name. */
inline uint8_t axisOf(const char* name, const char* prefix) {
  const size_t n = strlen(prefix);
  return strncmp(name, prefix, n) || !name[n] || name[n + 1] ? 0 : name[n] == 'x' ? 1 : name[n] == 'y' ? 2 : 0;
}
struct Hand {
  uint8_t on = 0;                           // the axes held: x 1, y 2
  float   x = 0.0f, y = 0.0f;
  void hold(const Def* s, uint8_t axis, float v) {
    if (!on) { x = s->d.home.x; y = s->d.home.y; }
    on |= axis;
    (axis == 1 ? x : y) = SnapshotField::clampf(v, 0.0f, axis == 1 ? SnapshotField::WIDE : 1.0f);
  }
  /* It stays while its block is edited — unless the edit is of the place. */
  void keep(const Hand& was, const Def* before, const Def* now) {
    if (was.on && before && now && before->d.pmode == now->d.pmode && before->d.home.x == now->d.home.x && before->d.home.y == now->d.home.y) *this = was;
  }
};

/* What a snapshot field remembers while it plays: the audio task's only. */
struct Clock {
  SnapshotField::State s;
  double         t = 0.0;                   // s, counted in rendered blocks
  float          hx = 0.0f, hy = 0.0f;      // the held place, glided
  bool           held = false;
  const Def*     seen = nullptr;
  void adopt(const Def* d, const Hand& h) {
    SnapshotField::pace(d->d, s, t);
    if (h.on && !held) { const SnapshotField::Pt at = SnapshotField::base(d->d, s, t); hx = at.x; hy = at.y; }
    held = h.on;
    if (!h.on) s.hand = false;
  }
  void advance(size_t frames, float rate, const Hand& h) {
    t += (double)frames / (double)rate;
    if (!h.on) return;
    hx += (h.x - hx) * HAND_GLIDE; hy += (h.y - hy) * HAND_GLIDE;
    s.hand = true; s.handX = hx; s.handY = hy;
  }
};

/* A NOTE OF A CONSTELLATION (Constellations.h) HAS A PLACE OF ITS OWN on its field: the field's, while this lives. */
struct PlaceOf {
  SnapshotField::State& s;
  const bool hand; const float x, y;
  PlaceOf(SnapshotField::State& st, bool on, SnapshotField::Pt p) : s(st), hand(st.hand), x(st.handX), y(st.handY) {
    if (on) { s.hand = true; s.handX = p.x; s.handY = p.y; }
  }
  ~PlaceOf() { s.hand = hand; s.handX = x; s.handY = y; }
};

/* A point of a block's plane, for the app (NIDMI_SNAPSHOT_FIELD): a voice's, or 255 the place itself. */
struct Spot { uint32_t bloc; uint8_t voice; float x, y; };

}  // namespace SnapshotFields
