/* THE INSTRUMENT MODULES OF THE CARD — see Instruments.h. No instrument is named here: they are
 * the modules of role "inst" this firmware carries (the generated registry, MESURES §378). -O3
 * like every DSP kernel here (Effects.cpp, sfz16.c): the regime the costs are measured in. */
#pragma GCC optimize ("O3")
#include <new>
#include "Instruments.h"

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <math.h>
#include "AudioEngine.h"
#include "ProcessCosts.h"
#include "BlockLoads.h"
#include "modules/Module.h"
#include "Effects.h"
#include "PsramArray.h"
#include "InstData.h"
#include "SnapshotFields.h"
#include "Constellations.h"
#include <esp_random.h>

namespace Instruments {
namespace {

constexpr size_t   MAX_FRAMES = 128;
constexpr uint8_t  NONE = 0;                    // a kind is the module's index + 1 (Modules::INST)
constexpr uint8_t  KINDS = Modules::INST_KINDS;   // the registry's and the loaded ones (§397)
constexpr float    QUIET = 1e-5f;               // -100 dB: a released voice under it is ending
constexpr uint16_t QUIET_BLOCKS = 40;           // … for 40 blocks (100 ms): free again
constexpr float    GAIN_GLIDE = 0.25f;          // a fader's move, over a few blocks
constexpr float    PLACE_GLIDE = 0.15f;         // a note's gain in a constellation, over ~20 ms

inline const Modules::Module* moduleOf(uint8_t kind) {
  return (kind > NONE && kind <= KINDS) ? Modules::instAt(kind - 1) : nullptr;   // the externals too (§397)
}

/* THE SNAPSHOT FIELD OF A BLOCK (SnapshotFields.h): its snapshots, each note its own settings. */
using SnapshotFieldDef = SnapshotFields::Def;

struct Entry {
  uint8_t  kind = NONE, group = 0, channel = 0, voices = 1;
  uint32_t bloc = 0;
  float    gain = 1.0f;
  float    p[Modules::PARAMS_MAX] = {};
  uint32_t dataKey = 0;                     // what the module reads (§448): InstData::keyOf(<path>), 0 none
  const uint8_t* dataPtr = nullptr;         // … once the sd-card task has read it; null: silence until then
  uint32_t dataBytes = 0;
  const SnapshotFieldDef* snapshotField = nullptr;          // its snapshots: each note has its own settings; null: those of `p`
  SnapshotFields::Hand hand;                      // the place held live (snapshot_field_x, snapshot_field_y)
  uint64_t held = 0;                        // the settings a CC or an automation holds: the centre its notes are around
};
struct Set {
  uint8_t n = 0, refused = 0;
  uint8_t lost = 0;          // the snapshot fields that could not be read: their blocks play their settings alone
  uint8_t over = 0;          // of the refused: past the PER_SLOT a cue holds
  char    unknown[96] = {};  // of the refused: the ids neither the firmware carries nor an external loaded (§467)
  Entry   e[PER_SLOT];
};

/* ONE VOICE: its DSP (PSRAM), and — the audio task's only — what it plays. */
struct Voice {
  uint8_t  note = 0;
  bool     open = false;          // its gate
  bool     sounding = false;      // rendered: open, or released and still ringing
  bool     reopen = false;        // stolen: closed for this block, opened at the next
  bool     fading = false;        // cut by the guard: faded out over this block, then free
  float    freq = 0.0f, vel = 0.0f;
  float    press = 0.0f;          // its note's pressure, 0..1 (§459)
  float    bend = 0.0f;           // its channel's pitch bend, -1..1 (§462)
  float    slide = -1.0f;         // its channel's slide (CC 74), 0..1; -1 none heard: the block's value
  uint8_t  channel = 0;           // the channel its note came on: MPE gives each note its own (§462)
  uint16_t quiet = 0;
  uint32_t age = 0;
  float    g = 1.0f;              // its gain in a constellation, glided to part.gain
  Constellations::Part part;      // what it has of its note there; tag 0: in none
};

/* What the notes of one instrument have of its snapshot field: the audio task's only. */
struct SnapshotFieldVoice {
  SnapshotField::Note n;
  float   now[Modules::PARAMS_MAX], goal[Modules::PARAMS_MAX];   // set on the voice, and where it glides
  uint8_t left = 0;                          // the blocks until there, then it is asked again
  bool    due = false;                       // a setting moved: asked once, even at rest
};
struct SnapshotFieldRun : SnapshotFields::Clock {
  SnapshotFieldVoice   v[VOICES_MAX];
};
using SnapshotFields::STEP;

constexpr uint8_t EXPRS = 5;      // the parameters the MIDI sets by itself (EXPR_ID)

/* THE PLACE OF ONE INSTRUMENT: its voices' DSP per kind (allocated by a writer, never freed) and
 * what the audio task ran there last (another block starts from silence). */
struct Unit {
  void*    dsp[KINDS > 0 ? KINDS : 1][VOICES_MAX] = {};
  Voice    v[VOICES_MAX];
  uint8_t  kind = NONE;
  uint32_t bloc = 0;
  float    gainNow = 0.0f;
  uint32_t clock = 0;
  uint8_t  limit = VOICES_MAX;    // the voices the guard leaves it, until the next cue (§383)
  int8_t   snap = -1;               // its module's "snap", -1 none: 1 for the first block of a note on a free voice — the
                                    //   settings it smooths start where they are, not where the last note left them
  uint8_t  snapped = 0;             // … the voices it is raised on
  SnapshotFieldRun* snapshotField = nullptr;        // allocated by a writer the first time a block of this place has a snapshot field, kept
  int8_t   expr[EXPRS] = {-1, -1, -1, -1, -1};  // its module's "pressure", "bend", "slide", "program", "midi" parameters, -1 none
  float    chanBend[17] = {};       // each channel's last pitch bend, -1..1: a note struck on it starts there
  float    chanSlide[17] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
};

/* THE EXPRESSIONS OF A NOTE (§459, §462): parameters a module names "pressure", "bend" and "slide" are set VOICE BY
 * VOICE — the pressure of its note, the pitch bend and the CC 74 of its channel (MPE gives each note its own channel;
 * a keyboard on one channel bends all its notes together). */
enum Expr : uint8_t { PRESSURE = 0, BEND = 1, SLIDE = 2, PROGRAM = 3, MIDI = 4 };
/* Two more, for every voice alike: "program", the program change heard (1 to 128, 0: none yet), and "midi", THE MESSAGES
 * THEMSELVES (Module.h, midiPacked): a module that has it is played as ONE instance, always running, that hears all its
 * block hears — its notes too, never note() — as a patch does in Pure Data. */
const char* const EXPR_ID[EXPRS] = {"pressure", "bend", "slide", "program", Modules::MIDI_PARAM};
void exprParamsOf(const Modules::Module* m, int8_t (&e)[EXPRS]) {
  for (uint8_t j = 0; j < EXPRS; j++) {
    e[j] = -1;
    for (uint8_t k = 0; m && k < m->paramCount; k++) if (!strcmp(m->params[k].id, EXPR_ID[j])) { e[j] = (int8_t)k; break; }
  }
}
int8_t snapOf(const Modules::Module* m) {
  for (uint8_t k = 0; m && k < m->paramCount; k++) if (!strcmp(m->params[k].id, "snap")) return (int8_t)k;
  return -1;
}
/* What the voice's parameter gets: the pressure, the larger of the block's and its note's; the bend, the block's plus
 * its channel's; the slide, its channel's once heard, else the block's. */
inline float exprValue(const Entry& x, const Voice& v, uint8_t j, int8_t k) {
  if (j == PRESSURE) return x.p[k] > v.press ? x.p[k] : v.press;
  if (j == BEND) { const float b = x.p[k] + v.bend; return b < -1.0f ? -1.0f : b > 1.0f ? 1.0f : b; }
  return v.slide >= 0.0f ? v.slide : x.p[k];
}
inline void setExpr(const Modules::Module* m, const Unit& un, const Entry& x, const Voice& v, void* d, uint8_t j) {
  if (d && un.expr[j] >= 0) m->set(d, (uint8_t)un.expr[j], exprValue(x, v, j, un.expr[j]));
}
inline bool isExpr(const Unit& un, uint8_t k) {
  for (const int8_t e : un.expr) if (e == (int8_t)k) return true;
  return false;
}
/* ── THE SNAPSHOT FIELD, in the audio task ── */
using SnapshotFields::governs;
/* Voice k's settings now. `strike`: all of them, set at once; else those that live, aimed at. */
void snapshotFieldAsk(const Modules::Module* m, Unit& un, const Entry& x, uint8_t k, void* h, bool strike) {
  const SnapshotField::Def& d = x.snapshotField->d;
  SnapshotFieldRun& run = *un.snapshotField;
  SnapshotFieldVoice& sv = run.v[k];
  float f[SnapshotField::GOV_MAX], c[SnapshotField::GOV_MAX];
  { const SnapshotFields::PlaceOf at(run.s, un.v[k].part.linked, un.v[k].part.hand);
    SnapshotField::felt(d, run.s, sv.n, run.t, f, !strike, SnapshotFields::centers(d, x.p, x.held, c)); }
  for (uint8_t i = 0; i < d.n; i++) {
    const uint8_t a = d.at[i];
    if ((!strike && !SnapshotField::isLive(d.flag[i])) || isExpr(un, a)) continue;
    const float v = SnapshotField::realOf(d, i, f[i]);
    sv.goal[a] = v;
    if (strike || d.flag[i] == 'i') {
      if (strike || v != sv.now[a]) m->set(h, a, v);
      sv.now[a] = v;
    }
  }
  sv.due = false;
}
/* One block of voice k: asked again every STEP while something moves, glided in between. */
inline void snapshotFieldStep(const Modules::Module* m, Unit& un, const Entry& x, uint8_t k, void* h) {
  SnapshotFieldRun& run = *un.snapshotField;
  SnapshotFieldVoice& sv = run.v[k];
  if (!sv.left) {
    if (!sv.due && !SnapshotField::awake(x.snapshotField->d, run.s, sv.n, run.t)) return;
    snapshotFieldAsk(m, un, x, k, h, false);
    sv.left = STEP;
  }
  const SnapshotField::Def& d = x.snapshotField->d;
  for (uint8_t i = 0; i < d.n; i++) {
    const uint8_t a = d.at[i];
    if (d.flag[i] != 'a' || sv.now[a] == sv.goal[a]) continue;
    sv.now[a] = sv.left == 1 ? sv.goal[a] : sv.now[a] + (sv.goal[a] - sv.now[a]) / (float)sv.left;
    if (!isExpr(un, a)) m->set(h, a, sv.now[a]);
  }
  sv.left--;
}
/* A unit is left: a module that may hold notes outside (Module.h, nidmi_midi_out) lets them go. */
inline void leave(Unit& un) {
  const Modules::Module* m = un.expr[MIDI] >= 0 ? moduleOf(un.kind) : nullptr;
  if (m && un.dsp[un.kind - 1][0]) m->clear(un.dsp[un.kind - 1][0]);
}

struct Slot {
  Set               posted;
  volatile uint32_t postedSeq = 0;
  volatile uint32_t cueSeq = 0;     // a new cue (configureFromCue): the guard's limits go
  uint32_t          cueSeen = 0;
  Set               running;
  uint32_t          runningSeq = 0;
  Unit              unit[PER_SLOT];
};
Slot (&slots)[SLOTS] = psramArray<Slot, SLOTS>();   // in PSRAM (§431)

portMUX_TYPE      mux = portMUX_INITIALIZER_UNLOCKED;
StaticSemaphore_t writersBuffer;
SemaphoreHandle_t writers = nullptr;

float tmpL[MAX_FRAMES], tmpR[MAX_FRAMES];     // audio-path scratch, internal RAM

/* The data of the instrument being rendered (§448): set by render() before its voices' compute, read by the
 * import nidmi_inst_data. The audio task's only. */
const uint8_t* renderingData = nullptr;
uint32_t       renderingBytes = 0;

inline Slot* slotOf(uint8_t s) { return s < SLOTS ? &slots[s] : nullptr; }

String valueOf(const String& params, const char* key) {
  const String k = String(key) + "=";
  int at = 0;
  while (at < (int)params.length()) {
    int end = params.indexOf(';', at);
    if (end < 0) end = params.length();
    String kv = params.substring(at, end);
    kv.trim();
    if (kv.startsWith(k)) return kv.substring(k.length());
    at = end + 1;
  }
  return String();
}

inline float clampTo(float v, const Modules::Param& s) { return v != v ? s.def : (v < s.lo ? s.lo : (v > s.hi ? s.hi : v)); }
inline float clampGain(float g) { return g != g ? 1.0f : (g < 0.0f ? 0.0f : (g > 4.0f ? 4.0f : g)); }

/* "<module>:<block>:<group>:<channel>:<voices>:<gain>:<setting 1>…". False: not a module of
 * role "inst" this firmware carries. */
NIDMI_COLD bool parseEntry(const String& item, Entry& x) {
  constexpr uint8_t FIELDS = 6 + Modules::PARAMS_MAX;
  String f[FIELDS];
  uint8_t n = 0;
  for (int at = 0; n < FIELDS;) {
    const int end = item.indexOf(':', at);
    f[n++] = item.substring(at, end < 0 ? item.length() : end);
    if (end < 0) break;
    at = end + 1;
  }
  uint8_t index = 0;
  const Modules::Module* m = Modules::findInst(f[0].c_str(), &index);
  if (!m) return false;
  x.kind    = index + 1;
  x.bloc    = (uint32_t)f[1].toInt();
  x.group   = (uint8_t)constrain(f[2].toInt(), 0, (long)AudioEngine::GROUP_MAX);
  x.channel = (uint8_t)constrain(f[3].toInt(), 0, 16L);
  const long v = (n > 4 && f[4].length()) ? f[4].toInt() : (long)m->voicesDef;
  x.voices  = (uint8_t)constrain(v, 1L, (long)(m->voicesMax ? m->voicesMax : VOICES_MAX));
  x.gain    = (n > 5 && f[5].length()) ? clampGain(f[5].toFloat()) : 1.0f;
  for (uint8_t i = 0; i < m->paramCount; i++)
    x.p[i] = (6 + i < n && f[6 + i].length()) ? clampTo(f[6 + i].toFloat(), m->params[i]) : m->params[i].def;
  return true;
}

void parseSnapshotFields(const String& params, Set& c);
NIDMI_COLD void parse(const String& params, Set& c) {
  c.n = 0; c.refused = 0;                              // in place: no Set temporary on the stack (§451)
  c.over = 0; c.unknown[0] = 0; c.lost = 0;
  for (Entry& x : c.e) x = Entry();
  const String list = valueOf(params, "inst");
  for (int at = 0; at < (int)list.length();) {
    int end = list.indexOf(',', at);
    if (end < 0) end = list.length();
    String item = list.substring(at, end);
    item.trim();
    if (item.length()) {
      Entry x;
      if (c.n >= PER_SLOT) { c.refused++; c.over++; }
      else if (parseEntry(item, x)) c.e[c.n++] = x;
      else { c.refused++; Modules::noteUnknown(item, c.unknown, sizeof c.unknown); }
    }
    at = end + 1;
  }
  /* `instdata=<block>:<path>,…` (§448): the file each block's module reads. */
  const String data = valueOf(params, "instdata");
  for (int at = 0; at < (int)data.length();) {
    int end = data.indexOf(',', at);
    if (end < 0) end = data.length();
    const String item = data.substring(at, end);
    const int colon = item.indexOf(':');
    if (colon > 0) {
      const uint32_t bloc = (uint32_t)item.substring(0, colon).toInt();
      String path = item.substring(colon + 1);
      path.trim();
      if (InstData::pathOk(path.c_str()))
        for (uint8_t j = 0; j < c.n; j++)
          if (c.e[j].bloc == bloc) {
            c.e[j].dataKey = InstData::keyOf(path.c_str());
            uint32_t n = 0;
            if (!InstData::find(path.c_str(), n)) InstData::want(path.c_str());   // read by the sd-card task
          }
    }
    at = end + 1;
  }
  parseSnapshotFields(params, c);
}

/* A snapshot field's place in the pool: one no set holds. Under the writers' lock; null: no PSRAM left. */
SnapshotFieldDef* freeSnapshotField(const Set& c) {
  static SnapshotFieldDef* pool[2 * SLOTS * PER_SLOT + PER_SLOT] = {};      // posted, running, and the set being made
  return SnapshotFields::freeOne(pool, [&](const SnapshotFieldDef* p) {
    bool used = false;
    for (uint8_t j = 0; j < c.n; j++) used |= c.e[j].snapshotField == p;
    portENTER_CRITICAL(&mux);
    for (const Slot& s : slots)
      for (uint8_t j = 0; j < PER_SLOT; j++) used |= s.posted.e[j].snapshotField == p || s.running.e[j].snapshotField == p;
    portEXIT_CRITICAL(&mux);
    return used;
  });
}
void parseSnapshotFields(const String& params, Set& c) {
  SnapshotFields::each(params, [&](uint32_t bloc, const char* text, uint32_t len) {
    for (uint8_t j = 0; j < c.n; j++) {
      Entry& x = c.e[j];
      const Modules::Module* m = moduleOf(x.kind);
      if (!m || x.bloc != bloc || x.snapshotField) continue;
      SnapshotFieldDef* s = freeSnapshotField(c);
      if (SnapshotFields::read<0>(s, text, len, m)) x.snapshotField = s;
      else c.lost++;
    }
  });
}

/* An entry's data: ready, its address; not yet, null (asked for by parse; dataReady gives it). */
void resolveData(Entry& x) {
  x.dataPtr = nullptr; x.dataBytes = 0;
  if (!x.dataKey) return;
  uint32_t n = 0;
  if (const uint8_t* d = InstData::find(x.dataKey, n)) { x.dataPtr = d; x.dataBytes = n; }
}

/* Its first `voices` DSPs of `kind`, built if missing (a writer: never the audio task). */
NIDMI_COLD bool ensure(Unit& u, uint8_t kind, uint8_t voices, String& reason) {
  const Modules::Module* m = moduleOf(kind);
  if (!m) return false;
  for (uint8_t i = 0; i < voices && i < VOICES_MAX; i++) {
    void*& d = u.dsp[kind - 1][i];
    if (d) continue;
    void* raw = heap_caps_malloc(m->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    void* h = raw ? m->create(raw, (int)AudioEngine::SAMPLE_RATE, *m) : nullptr;
    if (!h) {
      if (raw) heap_caps_free(raw);
      reason = String(m->id) + ": " + m->bytes + " B of PSRAM not available for voice " + (i + 1);
      return false;
    }
    __sync_synchronize();
    d = h;
    if (m->idle) Effects::startBackground();
  }
  return true;
}

void lockWriters() {
  if (!writers) {
    portENTER_CRITICAL(&mux);
    if (!writers) writers = xSemaphoreCreateMutexStatic(&writersBuffer);
    portEXIT_CRITICAL(&mux);
  }
  xSemaphoreTake(writers, portMAX_DELAY);
}
void unlockWriters() { xSemaphoreGive(writers); }

/* THE SET POSTED: each instrument in the unit that ran its block (its voices keep ringing), else
 * a free one; its voices' DSP allocated; then published whole. One refused is left out, and said. */
/* Called under the writers' lock (setSet). */
NIDMI_COLD bool post(Slot& s, Set& c, String& reason) {
  /* Out of the caller's stack: a Set is ~1.2 KB, loopTask has 8 KB (§448, §451). */
  /* In PSRAM too (§478): the writers' scratch, never the audio task's; in .data it took the internal RAM. */
  static Set& prev = psramArray<Set, 1>()[0];
  static Set& out  = psramArray<Set, 1>()[0];
  static Entry (&byUnit)[PER_SLOT] = psramArray<Entry, PER_SLOT>();
  prev = Set(); out = Set();
  portENTER_CRITICAL(&mux);
  prev = s.posted;
  portEXIT_CRITICAL(&mux);
  uint8_t unitOf[PER_SLOT];
  bool used[PER_SLOT] = {}, bound[PER_SLOT] = {};
  for (uint8_t j = 0; j < c.n; j++)
    for (uint8_t k = 0; k < prev.n; k++)
      if (prev.e[k].kind == c.e[j].kind && prev.e[k].bloc == c.e[j].bloc && !used[k]) {
        unitOf[j] = k; used[k] = bound[j] = true;
        break;
      }
  for (uint8_t j = 0; j < c.n; j++) {
    if (bound[j]) continue;
    for (uint8_t u = 0; u < PER_SLOT; u++) if (!used[u]) { unitOf[j] = u; used[u] = true; break; }
  }
  /* The units follow the entries' positions: reorder so that entry j runs in unit j. */
  out.refused = c.refused;
  bool ok = true;
  bool has[PER_SLOT] = {};
  for (uint8_t j = 0; j < c.n; j++) { byUnit[unitOf[j]] = c.e[j]; has[unitOf[j]] = true; }
  for (uint8_t u = 0; u < PER_SLOT; u++) {
    if (!has[u]) { out.e[u] = Entry(); continue; }
    if (!ensure(s.unit[u], byUnit[u].kind, byUnit[u].voices, reason)) { ok = false; out.refused++; out.e[u] = Entry(); continue; }
    out.e[u] = byUnit[u];
    resolveData(out.e[u]);
    Entry& x = out.e[u];
    if (!x.snapshotField) continue;
    if (!s.unit[u].snapshotField) {
      void* raw = heap_caps_malloc(sizeof(SnapshotFieldRun), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!raw) { x.snapshotField = nullptr; reason = "snapshotField: no PSRAM left"; ok = false; continue; }
      SnapshotFieldRun* run = new (raw) SnapshotFieldRun();
      __sync_synchronize();
      s.unit[u].snapshotField = run;
    }
    /* The place and the settings held live stay while their block is edited — unless the edit is of them. */
    const Entry& was = prev.e[u];
    if (was.kind == x.kind && was.bloc == x.bloc) { x.hand.keep(was.hand, was.snapshotField, x.snapshotField); SnapshotFields::keepHeld(was, x); }
  }
  out.n = PER_SLOT;                 // by position: an empty entry (kind NONE) is a free unit
  portENTER_CRITICAL(&mux);
  s.posted = out;
  s.postedSeq = s.postedSeq + 1;
  portEXIT_CRITICAL(&mux);
  return ok;
}

NIDMI_COLD bool setSet(uint8_t slot, const String& params, String& reason) {
  Slot* s = slotOf(slot);
  if (!s) return false;
  lockWriters();                                       // the set lives off the stack, under the lock (§451)
  static Set& c = psramArray<Set, 1>()[0];          // PSRAM, as post()'s (§478)
  parse(params, c);
  const uint8_t said = c.refused, lost = c.lost;
  const String why = Modules::refusedSaid("instrument", c.unknown, c.over, PER_SLOT);
  const bool ok = post(*s, c, reason);
  unlockWriters();
  if (said) {
    if (reason.length()) reason += "; ";
    reason += why;
  }
  if (lost) {
    if (reason.length()) reason += "; ";
    reason += String(lost) + " snapshotField(s) not of this module: played without";
  }
  return ok && !said;
}

inline float hzOf(uint8_t note) { return 440.0f * powf(2.0f, ((float)note - 69.0f) / 12.0f); }

void silence(Unit& u) {
  for (Voice& v : u.v) v = Voice();
  u.kind = NONE;
  u.bloc = 0;
  u.gainNow = 0.0f;
  u.limit = VOICES_MAX;
  u.snapped = 0;
}

/* The voices a unit may use: its block's, fewer if the guard took some. */
inline uint8_t usable(const Unit& u, const Entry& x) { return x.voices < u.limit ? x.voices : u.limit; }

}  // namespace

/* The constellations of their racks with them: the kits and the play-sf keyboard are in those too. */
bool configureFromCue(uint8_t slot, const String& params, String& reason) {
  const bool racks = Constellations::configureFromCue(slot, params, reason);
  return setSet(slot, params, reason) && racks;
}

void off(uint8_t slot) {
  Slot* s = slotOf(slot);
  if (!s) return;
  Constellations::off(slot);
  portENTER_CRITICAL(&mux);
  s->posted = Set();
  s->postedSeq = s->postedSeq + 1;
  s->cueSeq = s->cueSeq + 1;
  portEXIT_CRITICAL(&mux);
}

/* The place of the snapshot fields, held live. */
inline uint8_t handOf(const char* name) { return SnapshotFields::axisOf(name, "snapshot_field_"); }

NIDMI_COLD bool setParam(const char* name, float value, uint8_t mask, uint8_t group, uint32_t bloc) {
  if (const uint8_t axis = handOf(name)) {
    portENTER_CRITICAL(&mux);
    for (uint8_t s = 0; s < SLOTS; s++) {
      if (!(mask & (1u << s))) continue;
      bool any = false;
      for (Entry& x : slots[s].posted.e)
        if (x.snapshotField && (group == 0 || x.group == group) && (bloc == 0 || x.bloc == bloc)) {
          x.hand.hold(x.snapshotField, axis, value);
          any = true;
        }
      if (any) slots[s].postedSeq = slots[s].postedSeq + 1;
    }
    portEXIT_CRITICAL(&mux);
    return true;
  }
  uint8_t mi = 0, i = 0;
  if (!Modules::findInstParam(name, mi, i)) return false;
  const uint8_t kind = mi + 1;
  const float v = clampTo(value, Modules::instAt(mi)->params[i]);
  portENTER_CRITICAL(&mux);
  for (uint8_t s = 0; s < SLOTS; s++) {
    if (!(mask & (1u << s))) continue;
    Set& c = slots[s].posted;
    bool any = false;
    for (uint8_t j = 0; j < c.n; j++)
      if (c.e[j].kind == kind && (group == 0 || c.e[j].group == group) && (bloc == 0 || c.e[j].bloc == bloc)) {
        c.e[j].p[i] = v; any = true;
        if (c.e[j].snapshotField) c.e[j].held |= 1ull << i;            // the centre of its notes, now
      }
    if (any) slots[s].postedSeq = slots[s].postedSeq + 1;
  }
  portEXIT_CRITICAL(&mux);
  return true;
}

bool isParam(const char* name) {
  uint8_t mi, i;
  return handOf(name) || Modules::findInstParam(name, mi, i);
}

bool inOctaves(const char* name) {
  uint8_t mi, i;
  return Modules::findInstParam(name, mi, i) && Modules::instAt(mi)->params[i].octaves;
}

NIDMI_COLD uint8_t setBlockGain(uint32_t bloc, float gain, int8_t slot) {
  if (!bloc) return 0;
  const float g = clampGain(gain);
  uint8_t n = 0;
  portENTER_CRITICAL(&mux);
  for (uint8_t s = 0; s < SLOTS; s++) {
    if (slot >= 0 && slot != (int8_t)s) continue;
    Set& c = slots[s].posted;
    bool any = false;
    for (uint8_t j = 0; j < c.n; j++) if (c.e[j].kind != NONE && c.e[j].bloc == bloc) { c.e[j].gain = g; any = true; n++; }
    if (any) slots[s].postedSeq = slots[s].postedSeq + 1;
  }
  portEXIT_CRITICAL(&mux);
  return n;
}

bool armed(uint8_t slot) {
  const Slot* s = slotOf(slot);
  if (!s) return false;
  for (uint8_t j = 0; j < s->posted.n; j++) if (s->posted.e[j].kind != NONE) return true;
  return false;
}

uint32_t groups(uint8_t slot) {
  const Slot* s = slotOf(slot);
  if (!s) return 0;
  uint32_t m = 0;
  for (uint8_t j = 0; j < s->running.n; j++)
    if (s->running.e[j].kind != NONE && s->running.e[j].group <= AudioEngine::GROUP_MAX) m |= 1u << s->running.e[j].group;
  return m;
}

void beginBlock(uint8_t slot) {
  Slot* s = slotOf(slot);
  if (!s) return;
  if (s->cueSeq != s->cueSeen) {                          // a new cue: what the guard took comes back
    s->cueSeen = s->cueSeq;
    for (Unit& u : s->unit) u.limit = VOICES_MAX;
  }
  if (s->postedSeq == s->runningSeq) return;
  portENTER_CRITICAL(&mux);
  s->running = s->posted;
  s->runningSeq = s->postedSeq;
  portEXIT_CRITICAL(&mux);
  for (uint8_t u = 0; u < PER_SLOT; u++) {
    Unit& un = s->unit[u];
    const Entry& x = s->running.e[u];
    const Modules::Module* m = moduleOf(x.kind);
    if (!m) { if (un.kind != NONE) { leave(un); silence(un); } continue; }
    const bool fresh = un.kind != x.kind || un.bloc != x.bloc;
    if (fresh) {                                           // another block here: from silence
      if (un.kind != NONE) leave(un);
      for (uint8_t i = 0; i < VOICES_MAX; i++) if (un.dsp[x.kind - 1][i]) m->clear(un.dsp[x.kind - 1][i]);
      silence(un);
      un.kind = x.kind;
      un.bloc = x.bloc;
      un.gainNow = x.gain;
    }
    exprParamsOf(m, un.expr);
    un.snap = snapOf(m);
    if (fresh && x.snapshotField) {
      SnapshotFieldRun& run = *un.snapshotField;
      new (&run) SnapshotFieldRun;                         // in place: assigned, it is 2.6 KB of the audio task's 4 KB of stack
      run.s.seed = esp_random() | 1u;
    }
    if (x.snapshotField) {
      SnapshotFieldRun& run = *un.snapshotField;
      run.adopt(x.snapshotField, x.hand);
      if (run.seen != x.snapshotField) {              // another snapshot field, or none before: what it did not govern is as the block says
        for (SnapshotFieldVoice& sv : run.v)
          for (uint8_t k = 0; k < m->paramCount; k++)
            if (!run.seen || !governs(run.seen, k)) sv.now[k] = sv.goal[k] = x.p[k];
        run.seen = x.snapshotField;
      }
      for (SnapshotFieldVoice& sv : run.v) sv.due = true;
    } else if (un.snapshotField) un.snapshotField->seen = nullptr;
    if (un.expr[MIDI] >= 0 && un.limit) un.v[0].open = un.v[0].sounding = true;   // it runs, played or not (the guard's cut stays)
    for (uint8_t i = 0; i < x.voices; i++) {
      void* d = un.dsp[x.kind - 1][i];
      if (!d) continue;
      if (fresh && un.expr[PROGRAM] >= 0) m->set(d, (uint8_t)un.expr[PROGRAM], 0.0f);
      for (uint8_t k = 0; k < m->paramCount; k++)
        if (k != un.snap && !isExpr(un, k) && !governs(x.snapshotField, k)) m->set(d, k, x.p[k]);
      for (uint8_t j = 0; j < 3; j++) setExpr(m, un, x, un.v[i], d, j);   // what each voice's note says is kept
    }
    for (uint8_t i = x.voices; i < VOICES_MAX; i++) {        // fewer voices than before: they go
      if (un.v[i].sounding && un.dsp[x.kind - 1][i]) m->clear(un.dsp[x.kind - 1][i]);
      un.v[i] = Voice();
    }
  }
}

void note(uint8_t slot, uint8_t group, uint8_t channel, uint8_t n, uint8_t velocity) {
  Slot* s = slotOf(slot);
  if (!s) return;
  for (uint8_t u = 0; u < PER_SLOT; u++) {
    const Entry& x = s->running.e[u];
    Unit& un = s->unit[u];
    const Modules::Module* m = moduleOf(x.kind);
    if (!m || un.kind != x.kind || un.expr[MIDI] >= 0) continue;            // it hears messages (message())
    if (group != AudioEngine::GROUP_ALL && x.group != group) continue;       // another group's (§221)
    if (x.channel && channel && x.channel != channel) continue;               // its track's channel (§210)
    if (velocity == 0) {
      for (uint8_t i = 0; i < x.voices; i++) {
        Voice& v = un.v[i];
        if (v.open && v.note == n && (!channel || !v.channel || v.channel == channel)) {   // MPE: ITS note (§462)
          v.open = false; v.reopen = false;
          v.press = 0.0f;
          if (void* d = un.dsp[x.kind - 1][i]) {
            setExpr(m, un, x, v, d, PRESSURE);
            m->note(d, v.freq, 0.0f, v.vel);
          }
        }
      }
      continue;
    }
    /* Which voice: the one that plays this note, else a free one, else the oldest — among the
     * voices the guard leaves it (§383). */
    const Constellations::Part part = Constellations::part(slot, x.bloc);     // among the instruments of its rack, does it play it?
    if (!part.plays) continue;
    const uint8_t nv = usable(un, x);
    int8_t pick = -1;
    for (uint8_t i = 0; i < nv && pick < 0; i++)   // the same note again, on the same channel (MPE: two fingers, two voices)
      if (un.v[i].sounding && !un.v[i].fading && un.v[i].note == n && (!channel || !un.v[i].channel || un.v[i].channel == channel))
        pick = i;
    for (uint8_t i = 0; i < nv && pick < 0; i++) if (!un.v[i].sounding && un.dsp[x.kind - 1][i]) pick = i;
    if (pick < 0) {
      uint32_t oldest = UINT32_MAX;
      for (uint8_t i = 0; i < nv; i++) if (un.dsp[x.kind - 1][i] && un.v[i].age < oldest) { oldest = un.v[i].age; pick = i; }
    }
    if (pick < 0) continue;
    Voice& v = un.v[pick];
    void* d = un.dsp[x.kind - 1][pick];
    const bool wasOpen = v.open && !v.fading;
    if (un.snap >= 0 && !v.sounding) { m->set(d, (uint8_t)un.snap, 1.0f); un.snapped |= (uint8_t)(1u << pick); }
    v.fading = false;
    v.note = n;
    v.freq = hzOf(n);
    v.vel = (float)velocity / 127.0f;
    v.age = ++un.clock;
    v.quiet = 0;
    v.sounding = true;
    v.open = true;
    v.part = part;
    v.g = part.gain;
    v.press = 0.0f;                                                    // a new note starts unpressed (§459)
    v.channel = channel;                                               // … where its channel's bend and slide are (§462)
    { const uint8_t c = channel <= 16 ? channel : 0; v.bend = un.chanBend[c]; v.slide = un.chanSlide[c]; }
    if (x.snapshotField) {                                                     // where it lands, and its settings there
      SnapshotFieldRun& run = *un.snapshotField;
      SnapshotFieldVoice& sv = run.v[pick];
      { const SnapshotFields::PlaceOf at(run.s, part.linked, part.hand);
        SnapshotField::land(x.snapshotField->d, run.s, sv.n, n, v.vel, run.t); }
      snapshotFieldAsk(m, un, x, (uint8_t)pick, d, true);
      sv.left = (uint8_t)(pick % STEP);                          // a chord's voices asked in turn, not together
    }
    for (uint8_t j = 0; j < 3; j++) setExpr(m, un, x, v, d, j);        // before the note: it strikes with them
    if (wasOpen) { v.reopen = true; m->note(d, v.freq, 0.0f, v.vel); }   // closed one block: the envelope starts over
    else         { v.reopen = false; m->note(d, v.freq, 1.0f, v.vel); }
  }
}

void expression(uint8_t slot, uint8_t group, uint8_t channel, uint8_t n, uint8_t kind, float value) {
  Slot* s = slotOf(slot);
  if (!s || kind > PROGRAM) return;
  if (channel > 16) channel = 0;
  for (uint8_t u = 0; u < PER_SLOT; u++) {
    const Entry& x = s->running.e[u];
    Unit& un = s->unit[u];
    const Modules::Module* m = moduleOf(x.kind);
    if (!m || un.kind != x.kind) continue;
    if (group != AudioEngine::GROUP_ALL && x.group != group) continue;
    if (x.channel && channel && x.channel != channel) continue;
    /* the channel remembers its bend and slide: a note struck on it later starts there (channel 0: every channel) */
    if (kind == BEND)  { if (channel) un.chanBend[channel] = value;  else for (float& b : un.chanBend) b = value; }
    if (kind == SLIDE) { if (channel) un.chanSlide[channel] = value; else for (float& c : un.chanSlide) c = value; }
    if (un.expr[kind] < 0) continue;
    if (kind == PROGRAM) {                                               // the block's: its silent voices too
      for (uint8_t i = 0; i < x.voices; i++) if (void* d = un.dsp[x.kind - 1][i]) m->set(d, (uint8_t)un.expr[PROGRAM], value);
      continue;
    }
    for (uint8_t i = 0; i < x.voices; i++) {
      Voice& v = un.v[i];
      if (v.fading || !v.sounding) continue;
      if (channel && v.channel && v.channel != channel) continue;        // MPE: another note's channel
      if (kind == PRESSURE) {                                          // a pressure: the held note's (or the channel's)
        if (!v.open || (n != AudioEngine::TOUCH_CHANNEL && v.note != n)) continue;
        v.press = value;
      } else if (kind == BEND) v.bend = value;                         // a bend, a slide: what still rings follows
      else v.slide = value;
      setExpr(m, un, x, v, un.dsp[x.kind - 1][i], kind);
    }
  }
}

void message(uint8_t slot, uint8_t group, uint8_t channel, uint8_t status, uint8_t a, uint8_t b) {
  Slot* s = slotOf(slot);
  if (!s) return;
  for (uint8_t u = 0; u < PER_SLOT; u++) {
    const Entry& x = s->running.e[u];
    const Unit& un = s->unit[u];
    if (un.expr[MIDI] < 0 || un.kind == NONE || un.kind != x.kind) continue;
    if (group != AudioEngine::GROUP_ALL && x.group != group) continue;
    if (x.channel && channel && x.channel != channel) continue;
    const Modules::Module* m = moduleOf(x.kind);
    if (void* d = m ? un.dsp[x.kind - 1][0] : nullptr) m->set(d, (uint8_t)un.expr[MIDI], Modules::midiPacked(status, a, b));
  }
}

bool hearsMidi(uint8_t slot) {
  const Slot* s = slotOf(slot);
  if (!s) return false;
  for (const Unit& un : s->unit) if (un.kind != NONE && un.expr[MIDI] >= 0) return true;
  return false;
}

uint32_t bloc(uint8_t slot, uint8_t i) {
  const Slot* s = slotOf(slot);
  return (s && i < PER_SLOT && s->running.e[i].kind != NONE) ? s->running.e[i].bloc : 0;
}

bool render(uint8_t slot, uint8_t i, float* l, float* r, size_t frames, float e0, float de, float& peak,
            float panL, float panR) {
  peak = 0.0f;
  Slot* s = slotOf(slot);
  if (!s || i >= PER_SLOT || frames > MAX_FRAMES) return false;
  const Entry& x = s->running.e[i];
  Unit& un = s->unit[i];
  const Modules::Module* m = moduleOf(x.kind);
  if (!m || un.kind != x.kind) return false;
  /* The fader, glided block by block; the envelope of the block, sample by sample. */
  const float g0 = un.gainNow;
  un.gainNow += (x.gain - un.gainNow) * GAIN_GLIDE;
  if (fabsf(x.gain - un.gainNow) < 1e-4f) un.gainNow = x.gain;
  const float dg = (un.gainNow - g0) / float(frames);
  bool any = false;
  if (x.snapshotField) un.snapshotField->advance(frames, AudioEngine::SAMPLE_RATE, x.hand);
  renderingData = x.dataPtr;
  renderingBytes = x.dataBytes;
  for (uint8_t k = 0; k < x.voices; k++) {
    Voice& v = un.v[k];
    void* d = un.dsp[x.kind - 1][k];
    if (!v.sounding || !d) continue;
    const uint32_t t = ESP.getCycleCount();
    float* in[2]  = {tmpL, tmpR};
    float* out[2] = {tmpL, tmpR};
    if (v.part.tag) {
      const SnapshotField::Pt was = v.part.hand;
      if (Constellations::now(slot, v.part) && v.part.linked && x.snapshotField
          && (fabsf(v.part.hand.x - was.x) > 1e-4f || fabsf(v.part.hand.y - was.y) > 1e-4f)) un.snapshotField->v[k].due = true;
    }
    const float p0 = v.g, pd = v.part.gain - p0;
    v.g = fabsf(pd) < 1e-4f ? v.part.gain : p0 + pd * PLACE_GLIDE;
    const float dp = (v.g - p0) / float(frames);
    if (x.snapshotField) snapshotFieldStep(m, un, x, k, d);
    m->compute(d, (int)frames, in, out);
    if (un.snapped & (1u << k)) { un.snapped &= (uint8_t)~(1u << k); m->set(d, (uint8_t)un.snap, 0.0f); }
    if (v.reopen) { v.reopen = false; m->note(d, v.freq, 1.0f, v.vel); }
    const float* b = m->outputs > 1 ? tmpR : tmpL;
    float e = e0, gg = g0, vp = 0.0f, pg = p0;
    const float fade = v.fading ? 1.0f / float(frames) : 0.0f;   // cut by the guard: to 0 over this block
    float f = 1.0f;
    for (size_t n = 0; n < frames; n++, e += de, gg += dg, f -= fade, pg += dp) {
      const float k2 = e * gg * f * pg;
      const float a = tmpL[n], c = b[n];
      l[n] += a * k2 * panL;
      r[n] += c * k2 * panR;
      const float aa = fabsf(a) > fabsf(c) ? fabsf(a) : fabsf(c);
      if (aa > vp) vp = aa;
    }
    if (v.fading) {
      m->clear(d);
      v = Voice();
    } else if (!v.open) {
      if (vp < QUIET) { if (++v.quiet >= QUIET_BLOCKS) v.sounding = false; }
      else v.quiet = 0;
    }
    if (vp * un.gainNow * p0 > peak) peak = vp * un.gainNow * p0;
    any = true;
    const uint32_t dt = ESP.getCycleCount() - t;
    ProcessCosts::note(ProcessCosts::INST + (x.kind - 1), dt, (uint32_t)frames);
    BlockLoads::add(1, x.bloc, dt);
  }
  renderingData = nullptr;
  renderingBytes = 0;
  return any;
}

NIDMI_COLD void dataReady() {
  lockWriters();
  for (Slot& s : slots) {
    static Set& c = psramArray<Set, 1>()[0];   // under the writers' lock, out of the sd-card task's stack, in PSRAM (§478)
    portENTER_CRITICAL(&mux);
    c = s.posted;
    portEXIT_CRITICAL(&mux);
    bool changed = false;
    for (uint8_t j = 0; j < c.n; j++) {
      Entry& x = c.e[j];
      if (!x.dataKey) continue;
      uint32_t n = 0;
      const uint8_t* d = InstData::find(x.dataKey, n);
      if (d && d != x.dataPtr) { x.dataPtr = d; x.dataBytes = n; changed = true; }   // null: it keeps what it has
    }
    if (!changed) continue;
    portENTER_CRITICAL(&mux);
    for (uint8_t j = 0; j < c.n && j < s.posted.n; j++)
      if (s.posted.e[j].dataKey == c.e[j].dataKey) { s.posted.e[j].dataPtr = c.e[j].dataPtr; s.posted.e[j].dataBytes = c.e[j].dataBytes; }
    s.postedSeq = s.postedSeq + 1;
    portEXIT_CRITICAL(&mux);
  }
  unlockWriters();
}

NIDMI_COLD bool dataInUse(const uint8_t* data) {
  if (!data) return false;
  lockWriters();
  bool used = false;
  for (Slot& s : slots) {
    portENTER_CRITICAL(&mux);
    const bool current = s.runningSeq == s.postedSeq;
    for (uint8_t i = 0; i < s.posted.n; i++) used |= s.posted.e[i].dataPtr == data;
    /* what the audio task runs counts while it is what was posted — the releaseKind rule (§404): an older one
     * ends within the wait below, the next block adopts the posted set */
    if (current) for (uint8_t i = 0; i < s.running.n; i++) used |= s.running.e[i].dataPtr == data;
    portEXIT_CRITICAL(&mux);
  }
  if (!used) vTaskDelay(pdMS_TO_TICKS(10));
  unlockWriters();
  return used;
}

const uint8_t* renderedData(uint32_t* bytes) {
  if (bytes) *bytes = renderingBytes;
  return renderingData;
}

NIDMI_COLD bool shed() {
  /* Of the units that sound, the one whose voices cost the most now (measured, else the most
   * voices): its usable voices one fewer, the highest sounding one of them faded out. */
  Unit* best = nullptr;
  const Entry* bx = nullptr;
  float worst = 0.0f;
  for (Slot& s : slots)
    for (uint8_t u = 0; u < PER_SLOT; u++) {
      Unit& un = s.unit[u];
      const Entry& x = s.running.e[u];
      if (x.kind == NONE || un.kind != x.kind) continue;
      uint8_t n = 0;
      for (uint8_t i = 0; i < usable(un, x); i++) if (un.v[i].sounding && !un.v[i].fading) n++;
      if (n < 1) continue;   // its last voice goes too: one Rings alone took 107 % of the core (§384)
      const float mean = ProcessCosts::mean(ProcessCosts::INST + (x.kind - 1));
      const float cost = n * (mean > 0.0f ? mean : 1.0f);
      if (cost > worst) { worst = cost; best = &un; bx = &x; }
    }
  if (!best) return false;
  uint8_t top = usable(*best, *bx);
  int8_t cut = -1;
  for (int8_t i = (int8_t)top - 1; i >= 0 && cut < 0; i--) if (best->v[i].sounding && !best->v[i].fading) cut = i;
  best->limit = (uint8_t)cut;                        // the voices under `cut` stay; it, and above, go
  for (uint8_t i = (uint8_t)cut; i < top; i++) if (best->v[i].sounding) { best->v[i].fading = true; best->v[i].open = false; }
  if (best->limit)
    Serial.printf("[audio] core 1 over budget: a %s voice cut, %u left to block %lu until the next cue\n",
                  moduleOf(bx->kind)->id, (unsigned)best->limit, (unsigned long)bx->bloc);
  else
    Serial.printf("[audio] core 1 over budget: %s (block %lu) silenced until the next cue — one voice is too much\n",
                  moduleOf(bx->kind)->id, (unsigned long)bx->bloc);
  return true;
}

void background() {
  for (Slot& s : slots)
    for (Unit& u : s.unit)
      for (uint8_t k = 0; k < KINDS; k++) {
        const Modules::Module* m = Modules::instAt(k);
        if (!m || !m->idle) continue;
        for (uint8_t i = 0; i < VOICES_MAX; i++)
          if (u.dsp[k][i]) m->idle(u.dsp[k][i]);
      }
}

NIDMI_COLD void clear(uint8_t slot) {
  Slot* s = slotOf(slot);
  if (!s) return;
  for (Unit& u : s->unit) {
    for (uint8_t k = 0; k < KINDS; k++)
      if (const Modules::Module* m = Modules::instAt(k))
        for (uint8_t i = 0; i < VOICES_MAX; i++) if (u.dsp[k][i]) m->clear(u.dsp[k][i]);
    silence(u);
  }
}

uint32_t bytesOf(const char* kind) {
  const Modules::Module* m = Modules::findInst(kind);
  return m ? m->bytes : 0;
}

uint32_t psramBytes() {
  uint32_t n = 0;
  for (const Slot& s : slots)
    for (const Unit& u : s.unit)
      for (uint8_t k = 0; k < KINDS; k++)
        if (const Modules::Module* m = Modules::instAt(k))
          for (uint8_t i = 0; i < VOICES_MAX; i++) if (u.dsp[k][i]) n += m->bytes;
  return n;
}

NIDMI_COLD bool releaseKind(uint8_t kind) {
  if (kind <= NONE || kind > KINDS) return true;
  Effects::BackgroundLock bg;   // background() runs these DSPs' idle() from Effects' task (§431)
  lockWriters();
  bool used = false;
  for (Slot& s : slots) {
    portENTER_CRITICAL(&mux);
    const bool current = s.runningSeq == s.postedSeq;
    portEXIT_CRITICAL(&mux);
    for (uint8_t i = 0; i < s.posted.n; i++) used |= s.posted.e[i].kind == kind;
    /* What the audio task runs counts only while it is what was posted (§404): a slot freed after
     * a STOP is no longer rendered, and would never adopt its empty chain — the external it played
     * stayed held, never unloaded. A block that still runs the old chain ends within the wait below;
     * the next one adopts the posted chain. */
    if (!current) continue;
    for (uint8_t i = 0; i < s.running.n; i++) used |= s.running.e[i].kind == kind;
    for (const Unit& u : s.unit) used |= u.kind == kind;
  }
  if (!used) {
    vTaskDelay(pdMS_TO_TICKS(10));   // a block the audio task may still be in has ended
    for (Slot& s : slots)
      for (Unit& u : s.unit)
        for (uint8_t i = 0; i < VOICES_MAX; i++)
          if (void*& d = u.dsp[kind - 1][i]) { heap_caps_free(d); d = nullptr; }
  }
  unlockWriters();
  return !used;
}

NIDMI_COLD uint8_t spots(uint8_t slot, Spot* out, uint8_t max) {
  const Slot* s = slotOf(slot);
  if (!s) return 0;
  uint8_t n = 0;
  bool any = false;
  for (const Entry& x : s->running.e) any |= x.snapshotField != nullptr;
  /* No snapshot field of the pool is written meanwhile; a note half written is a wrong dot, once. A writer at work: next time. */
  if (!any || !max || !writers || xSemaphoreTake(writers, 0) != pdTRUE) return 0;
  for (uint8_t u = 0; u < PER_SLOT; u++) {
    const Entry& x = s->running.e[u];
    const Unit& un = s->unit[u];
    const SnapshotFieldDef* sp = x.snapshotField;
    if (!sp || !un.snapshotField || un.kind != x.kind) continue;
    const uint8_t first = n;
    for (uint8_t k = 0; k < x.voices && n < max; k++) {
      if (!un.v[k].sounding) continue;
      SnapshotField::State st = un.snapshotField->s;                        // a copy: the audio task's own is not touched
      const SnapshotFields::PlaceOf at(st, un.v[k].part.linked, un.v[k].part.hand);
      const SnapshotField::Pt p = SnapshotField::where(sp->d, st, un.snapshotField->v[k].n, un.snapshotField->t);
      out[n++] = {x.bloc, k, p.x, p.y};
    }
    /* The place itself: beside its notes, and without one as long as it moves — the plane follows it, never a clock of its own. */
    if ((n > first || sp->d.pmode != 0 || un.snapshotField->s.hand) && n < max) {
      const SnapshotField::Pt p = SnapshotField::base(sp->d, un.snapshotField->s, un.snapshotField->t);
      out[n++] = {x.bloc, 255, p.x, p.y};
    }
  }
  unlockWriters();
  return n;
}

NIDMI_COLD uint8_t held(uint8_t slot, SnapshotFields::Held* out, uint8_t max) {
  Slot* s = slotOf(slot);
  uint8_t n = 0;
  portENTER_CRITICAL(&mux);
  for (uint8_t j = 0; s && j < s->posted.n; j++) n += SnapshotFields::heldOf(s->posted.e[j], out + n, (uint8_t)(max - n));
  portEXIT_CRITICAL(&mux);
  return n;
}

NIDMI_COLD String status(uint8_t slot) {
  const Slot* s = slotOf(slot);
  if (!s) return "null";
  Set c;
  portENTER_CRITICAL(&mux);
  c = s->posted;
  portEXIT_CRITICAL(&mux);
  String j = "{\"set\":[";
  char b[128];
  bool first = true;
  for (uint8_t i = 0; i < c.n; i++) {
    const Entry& x = c.e[i];
    const Modules::Module* m = moduleOf(x.kind);
    if (!m) continue;
    uint8_t sounding = 0;
    for (uint8_t k = 0; k < x.voices; k++) if (s->unit[i].v[k].sounding) sounding++;
    snprintf(b, sizeof b, "%s{\"kind\":\"%s\",\"bloc\":%lu,\"group\":%u,\"channel\":%u,\"voices\":%u,\"sounding\":%u,\"limit\":%u,\"gain\":%.3f",
             first ? "" : ",", m->id, (unsigned long)x.bloc, (unsigned)x.group, (unsigned)x.channel,
             (unsigned)x.voices, (unsigned)sounding, (unsigned)usable(s->unit[i], x), x.gain);
    first = false;
    j += b;
    if (x.dataKey) {
      snprintf(b, sizeof b, ",\"data\":\"%s\",\"data_ready\":%s", InstData::pathOf(x.dataKey).c_str(),
               x.dataPtr ? "true" : "false");
      j += b;
    }
    if (x.snapshotField) {
      snprintf(b, sizeof b, ",\"snapshotField\":{\"snapshots\":%u,\"settings\":%u,\"held\":%s}", (unsigned)x.snapshotField->d.snapshots,
               (unsigned)x.snapshotField->d.n, x.hand.on ? "true" : "false");
      j += b;
    }
    /* Its settings apart, under "params": a setting named as a field of the entry ("kind") hid it (§430). */
    j += ",\"params\":{";
    for (uint8_t k = 0; k < m->paramCount; k++) {
      snprintf(b, sizeof b, "%s\"%s\":%.3f", k ? "," : "", m->params[k].id, x.p[k]);
      j += b;
    }
    j += "}}";
  }
  j += "],\"constellations\":" + Constellations::status(slot);
  snprintf(b, sizeof b, ",\"max\":%u,\"refused\":%u}", (unsigned)PER_SLOT, (unsigned)c.refused);
  j += b;
  return j;
}

}  // namespace Instruments

/* THE IMPORT (§448, Imports.cpp): what an instrument module reads, asked during its compute — the data its block
 * was given (InstData.h), null while the sd-card task reads it, or when its cue names none. */
extern "C" const void* nidmi_inst_data(uint32_t* bytes) { return Instruments::renderedData(bytes); }
