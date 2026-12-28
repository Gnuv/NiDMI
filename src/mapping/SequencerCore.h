#pragma once
/* THE SEQUENCERS OF THE SCRIPTS (PROPOSITION_SEQUENCEURS.md in the app repository): what `step.seq("name")` and
 * `markov.seq("name")` play at a step, and how their settings are read from a text.
 *
 * THE SAME CORE AS THE BROWSER'S, engines/core/midi-script/web/sequencer-core.js: a change here is a change there, and
 * `bash hardware/bench/sequencers/run.sh` (app repository) gives both the same texts and the same steps.
 *
 * - No Arduino, no allocation, no float, no clock: the caller gives the step's number, `n`, and never the core counts it. Two cards that
 *   name the same step play the same notes, whenever they joined.
 * - Chance is not drawn, it is CALCULATED from the seed and the step (`draw`): same name, same `seed`, same chance everywhere.
 * - step.seq has no past. markov.seq has one, its place: `reach` finds it for any step, a few steps at a time. */
#include <stdint.h>
#include <string.h>

namespace Sequencer {

constexpr uint8_t  STEPS_MAX = 64, PLACES_MAX = 16, HITS_MAX = 4;
constexpr uint16_t STEP = 960;                         // a step, in the units of a hit's times

struct Hit { uint8_t note, vel; uint16_t at, len; };   // `at`, `len`: 960 = one step

/* ── chance ── */
inline uint32_t mix(uint32_t h) { h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; return h ^ h >> 16; }
/* The `k`-th draw of step `n`, from 0 to `range` - 1. */
inline uint32_t draw(uint32_t seed, uint32_t n, uint32_t k, uint32_t range) {
  return (uint64_t)mix(mix(seed ^ (n * 0x9e3779b1u)) + k * 0x6c8e9cf5u) * range >> 32;
}
/* What a sequencer draws from: its name (FNV-1a of its bytes) and its setting `seed`. */
inline uint32_t seedOf(const char* name, size_t len, uint8_t seed) {
  uint32_t h = 2166136261u; for (size_t i = 0; i < len; i++) h = (h ^ (uint8_t)name[i]) * 16777619u;
  return mix(h + seed * 0x9e3779b1u);
}

/* ── step.seq ── */
struct Step {
  static constexpr const char* WORD = "step.seq";
  uint8_t steps = 16, direction = 0, duration = 60, seed = 0;
  uint8_t length[5];                                   // of the rows, in the order below
  uint8_t note[STEPS_MAX], on[STEPS_MAX], vel[STEPS_MAX], chance[STEPS_MAX], repeat[STEPS_MAX];
  Step() {
    memset(length, 16, sizeof length); memset(note, 60, sizeof note); memset(on, 1, sizeof on);
    memset(vel, 96, sizeof vel); memset(chance, 100, sizeof chance); memset(repeat, 1, sizeof repeat);
  }
};
/* Where a row of `len` values is at step `n`: forward, backward, there and back, at random. */
inline uint32_t place(uint32_t n, uint32_t len, uint8_t direction, uint32_t seed) {
  if (direction == 1) return len - 1 - n % len;
  if (direction == 3) return draw(seed, n, 0, len);
  if (direction == 0) return n % len;
  if (len < 2) return 0;
  n %= 2 * len - 2; return n < len ? n : 2 * len - 2 - n;
}
inline uint8_t play(const Step& d, uint32_t seed, uint32_t n, Hit* out) {
  if (!d.on[place(n, d.length[1], d.direction, seed)]) return 0;
  if (draw(seed, n, 1, 100) >= d.chance[place(n, d.length[3], d.direction, seed)]) return 0;
  const uint8_t note = d.note[place(n, d.length[0], d.direction, seed)], vel = d.vel[place(n, d.length[2], d.direction, seed)],
                times = d.repeat[place(n, d.length[4], d.direction, seed)];
  for (uint8_t i = 0; i < times; i++) out[i] = { note, vel, (uint16_t)(STEP * i / times), (uint16_t)(STEP * d.duration / (100 * times)) };
  return times;
}

/* ── markov.seq ── */
struct Markov {
  static constexpr const char* WORD = "markov.seq";
  uint8_t steps = 16, places = 8, duration = 60, seed = 0;
  uint8_t note[PLACES_MAX], vel[PLACES_MAX], stroke[PLACES_MAX];
  uint8_t force[STEPS_MAX], chance[STEPS_MAX];         // a step may force a place (1..places, 0: free), with a chance
  uint8_t link[PLACES_MAX][PLACES_MAX];                // the weight of each way
  Markov() {
    for (uint8_t i = 0; i < PLACES_MAX; i++) note[i] = 48 + i; 
    memset(vel, 96, sizeof vel); memset(stroke, 0, sizeof stroke); memset(force, 0, sizeof force); memset(chance, 100, sizeof chance);
    memset(link, 0, sizeof link);
  }
};
/* `next` is the step it has not taken yet; `at`, the place of the one before. Before the first step: the last place, so that a
 * sequencer without a way out of it starts at the first. */
struct Walk { uint32_t next = 0; uint8_t at = PLACES_MAX; };

/* The place step `n` imposes, 0 if none. Needs no past. */
inline uint8_t forced(const Markov& d, uint32_t seed, uint32_t n) {
  const uint8_t f = d.force[n % d.steps];
  return f && f <= d.places && draw(seed, n, 0, 100) < d.chance[n % d.steps] ? f : 0;
}
/* Every 4096 steps the walk starts again from the last place: a card that joins after a night has at most that many to take. */
constexpr uint32_t AGAIN = 4096;
/* Takes the step `w.next`. A place with no way out goes to the one after it. */
inline uint8_t walk(const Markov& d, uint32_t seed, Walk& w) {
  const uint32_t n = w.next++, from = n % AGAIN && w.at < d.places ? w.at : d.places - 1;
  if (const uint8_t f = forced(d, seed, n)) return w.at = f - 1;
  uint32_t sum = 0; for (uint8_t j = 0; j < d.places; j++) sum += d.link[from][j];
  if (!sum) return w.at = (from + 1) % d.places;
  uint32_t r = draw(seed, n, 1, sum); uint8_t to = 0;
  while (r >= d.link[from][to]) r -= d.link[from][to++];
  return w.at = to;
}
/* Brings the walk to just before step `n`, as if it had taken every step since the last start, `budget` steps at most a call: false while it is not
 * there. A forced place needs no past: the last one, looked for over four turns, spares what came before it. */
inline bool reach(const Markov& d, uint32_t seed, Walk& w, uint32_t n, uint32_t budget) {
  if (w.next == n) return true;
  if (w.next > n) w = Walk();
  if (w.next < n - n % AGAIN) { w = Walk(); w.next = n - n % AGAIN; }
  const uint32_t back = 4u * d.steps, low = n - w.next > back ? n - back : w.next;
  for (uint32_t j = n; j-- > low;) if (const uint8_t f = forced(d, seed, j)) { w.next = j + 1; w.at = f - 1; break; }
  while (w.next != n && budget--) walk(d, seed, w);
  return w.next == n;
}
/* What is heard at the place `at`: once, twice, three times, a roll that grows, or nothing. */
inline uint8_t play(const Markov& d, uint8_t at, Hit* out) {
  static constexpr uint16_t ROLL[4] = { 0, 403, 672, 835 };
  const uint8_t note = d.note[at], vel = d.vel[at], s = d.stroke[at];
  if (s == 4) return 0;
  if (s == 3) { for (uint8_t i = 0; i < 4; i++) out[i] = { note, (uint8_t)(50 + i * 20), ROLL[i], 115 }; return 4; }
  const uint8_t times = s + 1, less = s == 1 ? 14 : 12;
  for (uint8_t i = 0; i < times; i++)
    out[i] = { note, (uint8_t)(vel > i * less ? vel - i * less : 1), (uint16_t)(STEP * i / times), (uint16_t)(STEP * d.duration / (100 * times)) };
  return times;
}

/* ── THE TEXT ──
 *   step.seq("melody")        what it is: may be absent
 *   steps 16                  a setting a line, its name then its values; `//` starts a comment
 * A setting that is absent keeps its value, and the settings may come in any order. `read` changes nothing unless all of it reads. */
enum Wrong : uint8_t { FINE, UNKNOWN, COUNT, VALUE, LINK, OTHER, SECOND, EMPTY };   // OTHER: the text of another sequencer
struct Error { Wrong what = FINE; uint16_t line = 0; };

struct Words {                                         // the words of a line
  const char *p, *end;
  bool next(const char*& w, size_t& n) {
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    w = p; while (p < end && *p != ' ' && *p != '\t') p++;
    n = p - w; return n;
  }
};
inline bool is(const char* w, size_t n, const char* s) { return strlen(s) == n && !memcmp(w, s, n); }
/* Four digits at most; -1: not a number. */
inline int number(const char* w, size_t n) {
  if (!n || n > 4) return -1;
  int v = 0; for (size_t i = 0; i < n; i++) { if (w[i] < '0' || w[i] > '9') return -1; v = v * 10 + w[i] - '0'; }
  return v;
}
/* Exactly `count` values from `lo` to `hi`. */
inline Wrong values(Words l, uint8_t* to, uint8_t count, uint8_t lo, uint8_t hi) {
  const char* w; size_t n; uint8_t k = 0; Wrong bad = FINE;
  for (; l.next(w, n); k++) { if (k == count) return COUNT; const int v = number(w, n); if (v < lo || v > hi) bad = VALUE; else to[k] = v; }
  return k != count ? COUNT : bad;
}
/* The settings that say how many values the others have: read first. */
inline bool sizes(Step& d, const char* w, size_t n, Words l, Wrong& e) {
  if (!is(w, n, "steps")) return false;
  e = values(l, &d.steps, 1, 1, STEPS_MAX); return true;
}
inline bool sizes(Markov& d, const char* w, size_t n, Words l, Wrong& e) {
  if (is(w, n, "steps")) e = values(l, &d.steps, 1, 1, STEPS_MAX);
  else if (is(w, n, "places")) e = values(l, &d.places, 1, 3, PLACES_MAX);
  else return false;
  return true;
}
inline Wrong setting(Step& d, const char* w, size_t n, Words l) {
  if (is(w, n, "direction")) return values(l, &d.direction, 1, 0, 3);
  if (is(w, n, "duration"))  return values(l, &d.duration, 1, 5, 100);
  if (is(w, n, "seed"))      return values(l, &d.seed, 1, 0, 255);
  if (is(w, n, "length"))    return values(l, d.length, 5, 1, STEPS_MAX);
  if (is(w, n, "note"))      return values(l, d.note, d.steps, 0, 127);
  if (is(w, n, "on"))        return values(l, d.on, d.steps, 0, 1);
  if (is(w, n, "velocity"))  return values(l, d.vel, d.steps, 1, 127);
  if (is(w, n, "chance"))    return values(l, d.chance, d.steps, 0, 100);
  if (is(w, n, "repeat"))    return values(l, d.repeat, d.steps, 1, HITS_MAX);
  return UNKNOWN;
}
/* `link 1>2:100 2>7:60`: from, to, weight. The ways it does not name are closed. */
inline Wrong links(Markov& d, Words l) {
  memset(d.link, 0, sizeof d.link); const char* w; size_t n;
  while (l.next(w, n)) {
    const char *a = (const char*)memchr(w, '>', n), *b = a ? (const char*)memchr(a, ':', w + n - a) : nullptr; if (!b) return LINK;
    const int from = number(w, a - w), to = number(a + 1, b - a - 1), v = number(b + 1, w + n - b - 1);
    if (from < 1 || from > PLACES_MAX || to < 1 || to > PLACES_MAX || v < 0 || v > 100) return LINK;
    d.link[from - 1][to - 1] = v;
  }
  return FINE;
}
inline Wrong setting(Markov& d, const char* w, size_t n, Words l) {
  if (is(w, n, "duration")) return values(l, &d.duration, 1, 5, 200);
  if (is(w, n, "seed"))     return values(l, &d.seed, 1, 0, 255);
  if (is(w, n, "note"))     return values(l, d.note, d.places, 0, 127);
  if (is(w, n, "velocity")) return values(l, d.vel, d.places, 1, 127);
  if (is(w, n, "stroke"))   return values(l, d.stroke, d.places, 0, 4);
  if (is(w, n, "force"))    return values(l, d.force, d.steps, 0, PLACES_MAX);
  if (is(w, n, "chance"))   return values(l, d.chance, d.steps, 0, 100);
  if (is(w, n, "link"))     return links(d, l);
  return UNKNOWN;
}
inline void settle(Step& d) { for (uint8_t& l : d.length) if (l > d.steps) l = d.steps; }
inline void settle(Markov&) {}

/* `work` is where the text is read: the settings played, `d`, are only written once all of it is good. */
template <class D> Error read(const char* text, size_t size, D& d, D& work) {
  work = d; const char* const end = text + size;
  for (uint8_t pass = 0; pass < 2; pass++) {
    bool some = false; uint16_t line = 0;
    for (const char* p = text; p < end;) {
      line++; const char* nl = (const char*)memchr(p, '\n', end - p); const char *stop = nl ? nl : end, *start = p; p = nl ? nl + 1 : end;
      for (const char* c = start; c + 1 < stop; c++) if (c[0] == '/' && c[1] == '/') { stop = c; break; }
      if (stop > start && stop[-1] == '\r') stop--;
      Words l { start, stop }; const char* w; size_t n; if (!l.next(w, n)) continue;
      if (const char* q = (const char*)memchr(w, '(', stop - w)) {      // what it is
        if (some) return { SECOND, line };
        if (!is(w, q - w, D::WORD)) return { OTHER, line };
        some = false; continue;
      }
      some = true; Wrong e = FINE; const bool size = sizes(work, w, n, l, e);
      if (pass && !size) e = setting(work, w, n, l);
      if (e) return { e, line };
    }
    if (!some) return { EMPTY, 0 };
  }
  settle(work); d = work; return {};
}
/* The name a text gives, between the quotes; 0 if it gives none. */
inline size_t nameOf(const char* text, size_t size, const char*& name) {
  const char *a = (const char*)memchr(text, '"', size), *end = text + size; if (!a) return 0;
  const char* b = (const char*)memchr(a + 1, '"', end - a - 1); if (!b) return 0;
  name = a + 1; return b - name;
}


/* ── A SETTING TURNED WHILE IT PLAYS ── `s("melody.steps")` in a script. The settings of one value only. `keep` is called once, on the
 * settings read: past their number of steps the rows repeat themselves, so `steps` may grow, shrink and come back without losing a
 * value. A row that had every step keeps every step; a shorter one keeps its length. */
struct Kept { uint8_t steps = 16, length[5] = { 16, 16, 16, 16, 16 }; };
inline void again(uint8_t* row, uint8_t steps) { for (uint8_t i = steps; i < STEPS_MAX; i++) row[i] = row[i - steps]; }
inline Kept keep(Step& d) {
  Kept k; k.steps = d.steps; memcpy(k.length, d.length, sizeof k.length);
  again(d.note, d.steps); again(d.on, d.steps); again(d.vel, d.steps); again(d.chance, d.steps); again(d.repeat, d.steps);
  return k;
}
inline Kept keep(Markov& d) { Kept k; k.steps = d.steps; again(d.force, d.steps); again(d.chance, d.steps); return k; }
inline uint8_t within(int32_t v, uint8_t lo, uint8_t hi) { return v < lo ? lo : v > hi ? hi : v; }
/* False: it has no such setting. A value out of its range takes the nearest. */
inline bool turn(Step& d, const Kept& k, const char* w, size_t n, int32_t v) {
  if (is(w, n, "steps")) { d.steps = within(v, 1, STEPS_MAX); for (uint8_t i = 0; i < 5; i++) d.length[i] = k.length[i] == k.steps || k.length[i] > d.steps ? d.steps : k.length[i]; }
  else if (is(w, n, "direction")) d.direction = within(v, 0, 3);
  else if (is(w, n, "duration"))  d.duration = within(v, 5, 100);
  else if (is(w, n, "seed"))      d.seed = within(v, 0, 255);
  else return false;
  return true;
}
inline bool turn(Markov& d, const Kept&, const char* w, size_t n, int32_t v) {
  if (is(w, n, "steps"))         d.steps = within(v, 1, STEPS_MAX);
  else if (is(w, n, "places"))   d.places = within(v, 3, PLACES_MAX);
  else if (is(w, n, "duration")) d.duration = within(v, 5, 200);
  else if (is(w, n, "seed"))     d.seed = within(v, 0, 255);
  else return false;
  return true;
}

/* THE TEXTS OF A SCRIPT, one after the other: each starts at its first line, `step.seq("melody")`. */
struct Text { const char *from = nullptr, *word = nullptr, *name = nullptr; size_t size = 0, words = 0, len = 0; };
inline bool heads(const char* line, const char* stop, Text& t) {     // is this line the first of a text?
  const char* w; size_t n; Words l { line, stop }; if (!l.next(w, n)) return false;
  const char* q = (const char*)memchr(w, '(', stop - w), *c = nullptr;
  for (const char* i = w; i + 1 < stop && !c; i++) if (i[0] == '/' && i[1] == '/') c = i;
  if (!q || (c && c < q)) return false;
  t.from = line; t.word = w; t.words = q - w; t.name = nullptr; t.len = nameOf(q, stop - q, t.name); return true;
}
/* The next one from `p`, which moves past it; false: none is left. */
inline bool next(const char*& p, const char* end, Text& t) {
  bool some = false;
  while (p < end) {
    const char* nl = (const char*)memchr(p, '\n', end - p); const char *stop = nl ? nl : end; Text one;
    if (heads(p, stop, one)) { if (some) break; some = true; t = one; }
    p = nl ? nl + 1 : end;
  }
  if (some) t.size = p - t.from;
  return some;
}
/* The one of this name, or null. */
inline const char* section(const char* text, size_t size, const char* word, const char* name, size_t len, size_t& found) {
  Text t; found = 0;
  for (const char* p = text; next(p, text + size, t);)
    if (is(t.word, t.words, word) && t.len == len && !memcmp(t.name, name, len)) { found = t.size; return t.from; }
  return nullptr;
}

}  // namespace Sequencer
