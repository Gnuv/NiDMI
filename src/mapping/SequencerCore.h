#pragma once
/* THE SEQUENCERS OF THE SCRIPTS (PROPOSITION_SEQUENCEURS.md in the app repository): what `step.seq("name")`, `drum.seq("name")`,
 * `euclid.seq("name")` and `markov.seq("name")` play at a step, and how their settings are read from a text.
 *
 * THE SAME CORE AS THE BROWSER'S, engines/core/midi-script/web/sequencer-core.js: a change here is a change there, and
 * `bash hardware/bench/sequencers/run.sh` (app repository) gives both the same texts and the same steps.
 *
 * - No Arduino, no allocation, no float, no clock: the caller gives the step's number, `n`, and never the core counts it. Two cards that
 *   name the same step play the same notes, whenever they joined.
 * - Chance is not drawn, it is CALCULATED from the seed and the step (`draw`): same name, same `seed`, same chance everywhere.
 * - Only markov.seq has a past, its place: `reach` finds it for any step, a few steps at a time.
 * - ONE KIND IS ITS TABLE (`Kind`) and what it plays; reading, turning and keeping are written once, for all. Its settings are bytes, and
 *   its first two say how many values the others have. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <new>

namespace Sequencer {

constexpr uint8_t  STEPS_MAX = 64, PLACES_MAX = 16, LINES_MAX = 16, REPEAT_MAX = 4, HITS_MAX = 16;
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

/* ── drum.seq: a line is a note; each step of it, a strength or nothing ── */
struct Drum {
  uint8_t steps = 16, lines = 6, swing = 0;            // swing: how late every other step is, in hundredths of a step
  uint8_t length[LINES_MAX], mute[LINES_MAX], note[LINES_MAX], hit[LINES_MAX][STEPS_MAX];
  Drum() {                                             // a new one is heard: kick, snare, hat
    static constexpr uint8_t KIT[LINES_MAX] = { 36, 38, 42, 46, 76, 56, 45, 50, 49, 51, 39, 37, 54, 70, 62, 63 };
    memset(length, 16, sizeof length); memset(mute, 0, sizeof mute); memcpy(note, KIT, sizeof note); memset(hit, 0, sizeof hit);
    for (uint8_t i = 0; i < STEPS_MAX; i++) { if (i % 4 == 0) hit[0][i] = 110; if (i % 8 == 4) hit[1][i] = 100; if (i % 2 == 0) hit[2][i] = 80; }
  }
};
inline uint8_t play(const Drum& d, uint32_t n, Hit* out) {
  const uint16_t at = n & 1 ? STEP * d.swing / 100 : 0; uint8_t k = 0;
  for (uint8_t l = 0; l < d.lines; l++) if (const uint8_t v = d.hit[l][n % d.length[l]]) if (!d.mute[l]) out[k++] = { d.note[l], v, at, STEP / 5 };
  return k;
}

/* ── euclid.seq: rings of hits spread as evenly as can be, each with its own number of steps ── */
struct Euclid {
  uint8_t rings = 4, unused = 0;
  uint8_t steps[LINES_MAX], hits[LINES_MAX], rotation[LINES_MAX], note[LINES_MAX], vel[LINES_MAX], duration[LINES_MAX], mute[LINES_MAX];
  Euclid() {
    static constexpr uint8_t S[8] = { 16, 12, 16, 7, 9, 13, 8, 11 }, H[8] = { 5, 7, 3, 2, 4, 5, 3, 2 }, V[4] = { 110, 84, 90, 76 },
                             N[LINES_MAX] = { 48, 60, 67, 72, 55, 63, 70, 75, 51, 58, 65, 79, 43, 82, 53, 84 };
    for (uint8_t i = 0; i < LINES_MAX; i++) { steps[i] = S[i & 7]; hits[i] = H[i & 7]; vel[i] = V[i & 3]; }
    memcpy(note, N, sizeof note); memset(rotation, 0, sizeof rotation); memset(duration, 60, sizeof duration); memset(mute, 0, sizeof mute);
  }
};
inline uint8_t play(const Euclid& d, uint32_t n, Hit* out) {
  uint8_t k = 0;
  for (uint8_t l = 0; l < d.rings; l++) {
    const uint32_t s = d.steps[l], i = (n % s + s - d.rotation[l]) % s;
    if (!d.mute[l] && i * d.hits[l] % s < d.hits[l]) out[k++] = { d.note[l], d.vel[l], 0, (uint16_t)(STEP * d.duration[l] / 100) };
  }
  return k;
}

/* ── markov.seq ── */
struct Markov {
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
/* `link 1>2:100 2>7:60`: from, to, weight. The ways it does not name are closed. */
inline Wrong links(uint8_t* link, Words l) {
  memset(link, 0, PLACES_MAX * PLACES_MAX); const char* w; size_t n;
  while (l.next(w, n)) {
    const char *a = (const char*)memchr(w, '>', n), *b = a ? (const char*)memchr(a, ':', w + n - a) : nullptr; if (!b) return LINK;
    const int from = number(w, a - w), to = number(a + 1, b - a - 1), v = number(b + 1, w + n - b - 1);
    if (from < 1 || from > PLACES_MAX || to < 1 || to > PLACES_MAX || v < 0 || v > 100) return LINK;
    link[(from - 1) * PLACES_MAX + to - 1] = v;
  }
  return FINE;
}

/* ── THE TABLE OF A KIND ── */
enum How : uint8_t {
  ONE,                                                 // one value: what s("name.setting") may turn
  SIZE,                                                // one too, that says how many the others have: read first
  FIVE, FIRST, SECOND_,                                // as many values as: five, the first byte, the second
  EACH_STEP,                                           // as the first byte, and they repeat when there are more steps
  ROWS,                                                // `line1` to `line16`: a row of EACH_STEP for each
  LINKS
};
struct Setting { const char* word; uint16_t at; uint8_t lo, hi, how; };
struct Kind {
  const char*    word;
  const Setting* form;
  uint16_t       size;
  uint8_t        settings, lengths;                    // `lengths`: how many rows have a `length`, 0 if none
  uint16_t       length;                               // where they are
  void    (*fresh)(void* d);
  uint8_t (*play)(const void* d, uint32_t seed, uint32_t n, Walk& w, Hit* out);   // the hits of step `n`, HITS_MAX at most
};
#define NIDMI_AT(S, field) (uint16_t)offsetof(S, field)
constexpr Setting STEP_FORM[] = {
  { "steps", NIDMI_AT(Step, steps), 1, STEPS_MAX, SIZE }, { "direction", NIDMI_AT(Step, direction), 0, 3, ONE }, { "duration", NIDMI_AT(Step, duration), 5, 100, ONE },
  { "seed", NIDMI_AT(Step, seed), 0, 255, ONE }, { "length", NIDMI_AT(Step, length), 1, STEPS_MAX, FIVE }, { "note", NIDMI_AT(Step, note), 0, 127, EACH_STEP },
  { "on", NIDMI_AT(Step, on), 0, 1, EACH_STEP }, { "velocity", NIDMI_AT(Step, vel), 1, 127, EACH_STEP }, { "chance", NIDMI_AT(Step, chance), 0, 100, EACH_STEP },
  { "repeat", NIDMI_AT(Step, repeat), 1, REPEAT_MAX, EACH_STEP } };
constexpr Setting DRUM_FORM[] = {
  { "steps", NIDMI_AT(Drum, steps), 1, STEPS_MAX, SIZE }, { "lines", NIDMI_AT(Drum, lines), 1, LINES_MAX, SIZE }, { "swing", NIDMI_AT(Drum, swing), 0, 60, ONE },
  { "length", NIDMI_AT(Drum, length), 1, STEPS_MAX, SECOND_ }, { "mute", NIDMI_AT(Drum, mute), 0, 1, SECOND_ }, { "note", NIDMI_AT(Drum, note), 0, 127, SECOND_ },
  { "line", NIDMI_AT(Drum, hit), 0, 127, ROWS } };
constexpr Setting EUCLID_FORM[] = {
  { "rings", NIDMI_AT(Euclid, rings), 1, LINES_MAX, SIZE }, { "steps", NIDMI_AT(Euclid, steps), 1, STEPS_MAX, FIRST }, { "hits", NIDMI_AT(Euclid, hits), 0, STEPS_MAX, FIRST },
  { "rotation", NIDMI_AT(Euclid, rotation), 0, STEPS_MAX - 1, FIRST }, { "note", NIDMI_AT(Euclid, note), 0, 127, FIRST }, { "velocity", NIDMI_AT(Euclid, vel), 1, 127, FIRST },
  { "duration", NIDMI_AT(Euclid, duration), 5, 200, FIRST }, { "mute", NIDMI_AT(Euclid, mute), 0, 1, FIRST } };
constexpr Setting MARKOV_FORM[] = {
  { "steps", NIDMI_AT(Markov, steps), 1, STEPS_MAX, SIZE }, { "places", NIDMI_AT(Markov, places), 3, PLACES_MAX, SIZE }, { "duration", NIDMI_AT(Markov, duration), 5, 200, ONE },
  { "seed", NIDMI_AT(Markov, seed), 0, 255, ONE }, { "note", NIDMI_AT(Markov, note), 0, 127, SECOND_ }, { "velocity", NIDMI_AT(Markov, vel), 1, 127, SECOND_ },
  { "stroke", NIDMI_AT(Markov, stroke), 0, 4, SECOND_ }, { "force", NIDMI_AT(Markov, force), 0, PLACES_MAX, EACH_STEP }, { "chance", NIDMI_AT(Markov, chance), 0, 100, EACH_STEP },
  { "link", NIDMI_AT(Markov, link), 0, 100, LINKS } };
constexpr uint32_t BUDGET = 256;                       // the steps a walk may take at once, to catch up
template <class D> void begin(void* d) { new (d) D(); }
constexpr Kind KINDS[] = {
  { "step.seq", STEP_FORM, sizeof(Step), sizeof STEP_FORM / sizeof *STEP_FORM, 5, NIDMI_AT(Step, length), begin<Step>,
    [](const void* d, uint32_t seed, uint32_t n, Walk&, Hit* out) { return play(*(const Step*)d, seed, n, out); } },
  { "drum.seq", DRUM_FORM, sizeof(Drum), sizeof DRUM_FORM / sizeof *DRUM_FORM, LINES_MAX, NIDMI_AT(Drum, length), begin<Drum>,
    [](const void* d, uint32_t, uint32_t n, Walk&, Hit* out) { return play(*(const Drum*)d, n, out); } },
  { "euclid.seq", EUCLID_FORM, sizeof(Euclid), sizeof EUCLID_FORM / sizeof *EUCLID_FORM, 0, 0, begin<Euclid>,
    [](const void* d, uint32_t, uint32_t n, Walk&, Hit* out) { return play(*(const Euclid*)d, n, out); } },
  { "markov.seq", MARKOV_FORM, sizeof(Markov), sizeof MARKOV_FORM / sizeof *MARKOV_FORM, 0, 0, begin<Markov>,
    [](const void* d, uint32_t seed, uint32_t n, Walk& w, Hit* out) {
      const Markov& m = *(const Markov*)d; return reach(m, seed, w, n, BUDGET) ? play(m, walk(m, seed, w), out) : (uint8_t)0; } },
};
#undef NIDMI_AT
constexpr size_t DATA_MAX = sizeof(Drum);
static_assert(sizeof(Step) <= DATA_MAX && sizeof(Euclid) <= DATA_MAX && sizeof(Markov) <= DATA_MAX, "DATA_MAX is the largest");
struct Data { uint8_t b[DATA_MAX]; };                  // the settings of any of them

inline const Kind* kindOf(const char* w, size_t n) { for (const Kind& k : KINDS) if (is(w, n, k.word)) return &k; return nullptr; }
inline uint8_t countOf(const Setting& f, const uint8_t* d) { return f.how <= SIZE ? 1 : f.how == FIVE ? 5 : f.how == SECOND_ ? d[1] : d[0]; }
/* The setting of this word, and where its values are; null: it has none. */
inline const Setting* settingOf(const Kind& k, const char* w, size_t n, size_t& at) {
  for (uint8_t i = 0; i < k.settings; i++) {
    const Setting& f = k.form[i]; at = f.at;
    if (f.how != ROWS) { if (is(w, n, f.word)) return &f; continue; }
    const size_t head = strlen(f.word); if (n <= head || memcmp(w, f.word, head) || w[head] == '0') continue;
    const int row = number(w + head, n - head); if (row >= 1 && row <= LINES_MAX) { at += (row - 1) * STEPS_MAX; return &f; }
  }
  return nullptr;
}
inline uint32_t seedIn(const Kind& k, const uint8_t* d, const char* name, size_t len) {
  size_t at; return seedOf(name, len, settingOf(k, "seed", 4, at) ? d[at] : 0);
}
/* What holds between the settings, once they are all read: a row is not longer than the pattern, a ring has no more hits than steps. */
inline void settle(const Kind& k, uint8_t* d) {
  for (uint8_t i = 0; i < k.lengths; i++) if (d[k.length + i] > d[0]) d[k.length + i] = d[0];
  if (k.form == EUCLID_FORM) { Euclid& e = *(Euclid*)d; for (uint8_t i = 0; i < LINES_MAX; i++) { if (e.hits[i] > e.steps[i]) e.hits[i] = e.steps[i]; e.rotation[i] %= e.steps[i]; } }
}

/* `work` is where the text is read: the settings played, `d`, are only written once all of it is good. */
inline Error read(const Kind& k, const char* text, size_t size, Data& d, Data& work) {
  memcpy(work.b, d.b, k.size); const char* const end = text + size;
  for (uint8_t pass = 0; pass < 2; pass++) {
    bool some = false; uint16_t line = 0;
    for (const char* p = text; p < end;) {
      line++; const char* nl = (const char*)memchr(p, '\n', end - p); const char *stop = nl ? nl : end, *start = p; p = nl ? nl + 1 : end;
      for (const char* c = start; c + 1 < stop; c++) if (c[0] == '/' && c[1] == '/') { stop = c; break; }
      if (stop > start && stop[-1] == '\r') stop--;
      Words l { start, stop }; const char* w; size_t n; if (!l.next(w, n)) continue;
      if (const char* q = (const char*)memchr(w, '(', stop - w)) {      // what it is
        if (some) return { SECOND, line };
        if (!is(w, q - w, k.word)) return { OTHER, line };
        some = false; continue;
      }
      some = true; size_t at; const Setting* f = settingOf(k, w, n, at); Wrong e = FINE;
      if (!f) { if (pass) e = UNKNOWN; }
      else if (pass || f->how == SIZE) e = f->how == LINKS ? links(work.b + at, l) : values(l, work.b + at, countOf(*f, work.b), f->lo, f->hi);
      if (e) return { e, line };
    }
    if (!some) return { EMPTY, 0 };
  }
  settle(k, work.b); memcpy(d.b, work.b, k.size); return {};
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
struct Kept { uint8_t steps = 16, length[LINES_MAX]; };
inline Kept keep(const Kind& k, uint8_t* d) {
  Kept was; was.steps = d[0]; memcpy(was.length, d + k.length, k.lengths);
  for (uint8_t i = 0; i < k.settings; i++) {
    const Setting& f = k.form[i];
    for (uint8_t r = 0; r < (f.how == ROWS ? LINES_MAX : f.how == EACH_STEP); r++) { uint8_t* row = d + f.at + r * STEPS_MAX; for (uint8_t j = d[0]; j < STEPS_MAX; j++) row[j] = row[j - d[0]]; }
  }
  return was;
}
/* False: it has no such setting. A value out of its range takes the nearest. */
inline bool turn(const Kind& k, uint8_t* d, const Kept& was, const char* w, size_t n, int32_t v) {
  size_t at; const Setting* f = settingOf(k, w, n, at); if (!f || f->how > SIZE) return false;
  d[at] = v < f->lo ? f->lo : v > f->hi ? f->hi : v;
  if (!at) for (uint8_t i = 0; i < k.lengths; i++) d[k.length + i] = was.length[i] == was.steps || was.length[i] > d[0] ? d[0] : was.length[i];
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
