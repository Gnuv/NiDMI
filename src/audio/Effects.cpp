/* THE EFFECTS OF THE CARD — see Effects.h. No effect is named here: they are the modules this
 * firmware carries (src/audio/modules/, the generated registry — MESURES §284). -O3 like every
 * DSP kernel here (sfz16.c): the regime they were measured in (MESURES §209). */
#pragma GCC optimize ("O3")
#include "Effects.h"

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <new>
#include "AudioEngine.h"
#include "ProcessCosts.h"
#include "BlockLoads.h"
#include "modules/Module.h"
#include "Instruments.h"
#include "PsramArray.h"
#include "../mapping/MappingEngine.h"   // FluxRegistry: what a module says (§380)

namespace Effects {
namespace {

constexpr size_t  MAX_FRAMES = 128;
constexpr uint8_t NONE = 0;                 // a kind is the module's index + 1 (Modules::FX)
constexpr uint8_t NO_GROUP = 0xFF;          // fxmix absent: no effect of the MIX zone
constexpr uint8_t KINDS = Modules::FX_KINDS;   // the registry's and the loaded ones (§397)

inline const Modules::Module* moduleOf(uint8_t kind) {
  return (kind > NONE && kind <= KINDS) ? Modules::fxAt(kind - 1) : nullptr;   // the externals too (§397)
}

/* ONE EFFECT OF A CHAIN: its kind, its block, its group, its settings (module.json order),
 * and the unit whose DSP runs it. */
struct Entry {
  uint8_t  kind = NONE, group = 0, unit = 0;
  uint32_t bloc = 0;
  float    p[Modules::PARAMS_MAX] = {};
  const SnapshotFields::Def* snapshotField = nullptr;   // its snapshots, a place among them; null: its settings alone
  SnapshotFields::Hand hand;                      // that place held live (fxsnapshot_field_x, fxsnapshot_field_y)
  uint64_t held = 0;                        // the settings a CC or an automation holds (Instruments.cpp)
};
struct Chain {
  uint8_t n = 0, mixGroup = NO_GROUP, refused = 0;
  uint8_t lost = 0;          // the snapshot fields that could not be read: their effects play their settings alone
  uint8_t over = 0;          // of the refused: past the PER_SLOT a cue holds
  char    unknown[96] = {};  // of the refused: the ids neither the firmware carries nor an external loaded (§467)
  Entry   e[PER_SLOT];
};

/* THE SNAPSHOT FIELD OF AN EFFECT, in the audio task: its place is the only note there is. */
struct SnapshotFieldRun : SnapshotFields::Clock {
  SnapshotField::Note n;
  float   now[Modules::PARAMS_MAX], goal[Modules::PARAMS_MAX];   // set on the effect, and where it glides
  uint8_t left = 0;                         // the blocks until there, then it is asked again
  bool    due = false;                      // a setting moved: asked once, even at rest
  uint8_t lastNote = 0xFF;                  // the MIX zone hears a note once, however many groups play it
  double  lastAt = -1.0;
};

/* THE DSP OF ONE PLACE: one per module kind at most, in PSRAM, allocated by a writer the first
 * time a chain binds that kind to it, never freed. `kind`/`bloc`: what the audio task ran there
 * last — another block starts from silence. */
struct Unit {
  void*    dsp[KINDS > 0 ? KINDS : 1] = {};
  uint8_t  kind = NONE;
  uint32_t bloc = 0;
  SnapshotFieldRun* snapshotField = nullptr; // allocated by a writer the first time an effect of this place has a snapshot field, kept
  int8_t   midi = -1;            // the parameter that is given the MIDI messages (Module.h), -1 none
};

struct Slot {
  Chain             posted;          // the writers', under `mux`
  volatile uint32_t postedSeq = 0;
  Chain             running;         // the audio task's, adopted at the start of a block
  uint32_t          runningSeq = 0;
  Unit              unit[PER_SLOT];
};
Slot (&slots)[SLOTS] = psramArray<Slot, SLOTS>();   // in PSRAM (§431)

portMUX_TYPE      mux = portMUX_INITIALIZER_UNLOCKED;   // a chain is copied whole, under it
StaticSemaphore_t writersBuffer;
SemaphoreHandle_t writers = nullptr;                    // the writers that allocate, one at a time

/* The guard's work (shed): the kinds dropped until the next cue, a bit each — the dearest
 * measured first (ProcessCosts), the heaviest in PSRAM when nothing is measured yet. */
volatile uint64_t dropped = 0;   // 64 bits: 18 kinds + 16 externals (§431)

float tmpL[MAX_FRAMES], tmpR[MAX_FRAMES];   // audio-path scratch, internal RAM (the slots in turn)

/* WHAT THE MODULES SAY (§380): each kind's outputs to the scripts' bus, left by the audio task
 * after compute (a float write, no lock), published by the loop (publishBus). Two blocks of the
 * same kind share the names: the last one rendered wins, as two blocks running the same script. */
float             busVal[KINDS > 0 ? KINDS : 1][Modules::BUS_MAX];
volatile uint32_t busTick[KINDS > 0 ? KINDS : 1];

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

/* "<module id>:<block>:<group>:<setting 1>:<setting 2>…", e.g. "low-pass:229:2:1200:0.707" —
 * the settings in module.json order. False: not a module this firmware carries. */
NIDMI_COLD bool parseEntry(const String& item, Entry& x) {
  constexpr uint8_t FIELDS = 3 + Modules::PARAMS_MAX;
  String f[FIELDS];
  uint8_t n = 0;
  for (int at = 0; n < FIELDS;) {
    const int end = item.indexOf(':', at);
    f[n++] = item.substring(at, end < 0 ? item.length() : end);
    if (end < 0) break;
    at = end + 1;
  }
  uint8_t index = 0;
  const Modules::Module* m = Modules::find(f[0].c_str(), &index);
  if (!m) return false;
  x.kind  = index + 1;
  x.bloc  = (uint32_t)f[1].toInt();
  x.group = (uint8_t)constrain(f[2].toInt(), 0, (long)AudioEngine::GROUP_MAX);
  for (uint8_t i = 0; i < m->paramCount; i++)
    x.p[i] = (3 + i < n && f[3 + i].length()) ? clampTo(f[3 + i].toFloat(), m->params[i]) : m->params[i].def;
  return true;
}

/* A snapshot field's place in the pool: one no chain holds. Under the writers' lock; null: no PSRAM left. */
SnapshotFields::Def* freeSnapshotField(const Chain& c) {
  static SnapshotFields::Def* pool[2 * SLOTS * PER_SLOT + PER_SLOT] = {};   // posted, running, and the chain being made
  return SnapshotFields::freeOne(pool, [&](const SnapshotFields::Def* p) {
    bool used = false;
    for (uint8_t j = 0; j < c.n; j++) used |= c.e[j].snapshotField == p;
    portENTER_CRITICAL(&mux);
    for (const Slot& s : slots) {
      for (uint8_t j = 0; j < s.posted.n; j++) used |= s.posted.e[j].snapshotField == p;
      for (uint8_t j = 0; j < s.running.n; j++) used |= s.running.e[j].snapshotField == p;
    }
    portEXIT_CRITICAL(&mux);
    return used;
  });
}

/* The chain a cue (or the route) says: `fx` in signal order, `fxmix` the MIX zone's group. */
NIDMI_COLD void parse(const String& params, Chain& c) {
  c.n = 0; c.mixGroup = NO_GROUP; c.refused = 0;      // in place: `c = Chain()` put a 2.3 KB temporary on the stack (§451)
  c.over = 0; c.unknown[0] = 0;
  for (Entry& x : c.e) x = Entry();
  const String mix = valueOf(params, "fxmix");
  c.mixGroup = mix.length() ? (uint8_t)constrain(mix.toInt(), 0, (long)AudioEngine::GROUP_MAX) : NO_GROUP;
  const String list = valueOf(params, "fx");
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
  c.lost = 0;
  SnapshotFields::each(params, [&](uint32_t bloc, const char* text, uint32_t len) {
    for (uint8_t j = 0; j < c.n; j++) {
      Entry& x = c.e[j];
      const Modules::Module* m = moduleOf(x.kind);
      if (!m || x.bloc != bloc || x.snapshotField) continue;
      SnapshotFields::Def* s = freeSnapshotField(c);
      if (SnapshotFields::read<1>(s, text, len, m)) x.snapshotField = s;
      else c.lost++;
    }
  });
}

/* THE BACKGROUND WORK (§387): the modules with an idle() — their main loop's, as on the hardware
 * (Clouds' FFTs), and a wipe too heavy for the audio task (Clouds', Elements' 180 KB) — get it from this
 * task, core 0, priority 1 (with sd-card: under the streams, the MIDI; it sleeps a tick
 * every round, so IDLE0 always runs). Started the first time such a module is built, it runs EVERY DSP
 * built of them, the effects' here and the instruments' (Instruments::background) — a wipe asked by a
 * drained slot waits for no cue; idle() returns at once when it has nothing to do. The module guards what
 * may not overlap its compute() and clear() (Module.h). Its stack in internal RAM: it reads the
 * modules' tables in flash. */
TaskHandle_t idleTask = nullptr;
void idleLoop(void*) {
  for (;;) {
    lockBackground();   // a module's DSP and code are not freed under its idle() (§431)
    for (Slot& s : slots)
      for (Unit& u : s.unit)
        for (uint8_t k = 0; k < KINDS; k++) {
          void* d = u.dsp[k];
          const Modules::Module* m = d ? Modules::fxAt(k) : nullptr;
          if (m && m->idle) m->idle(d);
        }
    Instruments::background();
    unlockBackground();
    vTaskDelay(1);
  }
}

/* The DSP of `kind` in that unit, built if it has none yet (a writer: never the audio task). */
NIDMI_COLD bool ensure(Unit& u, uint8_t kind, String& reason) {
  const Modules::Module* m = moduleOf(kind);
  if (!m) return false;
  void*& d = u.dsp[kind - 1];
  if (d) return true;
  void* raw = heap_caps_malloc(m->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  void* h = raw ? m->create(raw, (int)AudioEngine::SAMPLE_RATE, *m) : nullptr;
  if (!h) {
    if (raw) heap_caps_free(raw);
    reason = String(m->id) + ": " + m->bytes + " B of PSRAM not available";
    return false;
  }
  d = h;
  if (m->idle) startBackground();
  return true;
}

inline bool hasDsp(const Unit& u, uint8_t kind) { return kind > NONE && kind <= KINDS && u.dsp[kind - 1] != nullptr; }

void lockWriters() {
  if (!writers) {
    portENTER_CRITICAL(&mux);
    if (!writers) writers = xSemaphoreCreateMutexStatic(&writersBuffer);
    portEXIT_CRITICAL(&mux);
  }
  xSemaphoreTake(writers, portMAX_DELAY);
}
void unlockWriters() { xSemaphoreGive(writers); }

/* THE CHAIN POSTED: each effect bound to a unit — the one that ran its block, so that it keeps
 * its state (a reverb's tail), else a free one — its DSP allocated, then the chain published
 * whole. An effect whose PSRAM is refused is left out, and said. */
/* Called under the writers' lock (setChain). */
NIDMI_COLD bool post(Slot& s, Chain& c, String& reason) {
  /* Under the lock, off the caller's stack (a chain is ~2.3 KB, loopTask has 8 KB: §451) and in PSRAM: the
   * writers' scratch, never the audio task's — in .data it took the internal RAM that decides (§478). */
  static Chain& prev = psramArray<Chain, 1>()[0];
  portENTER_CRITICAL(&mux);
  prev = s.posted;
  portEXIT_CRITICAL(&mux);
  bool used[PER_SLOT] = {}, bound[PER_SLOT] = {};
  for (uint8_t j = 0; j < c.n; j++)
    for (uint8_t k = 0; k < prev.n; k++) {
      const Entry& was = prev.e[k];
      if (was.kind == c.e[j].kind && was.bloc == c.e[j].bloc && !used[was.unit]) {
        c.e[j].unit = was.unit;
        c.e[j].hand.keep(was.hand, was.snapshotField, c.e[j].snapshotField);
        SnapshotFields::keepHeld(was, c.e[j]);
        used[was.unit] = bound[j] = true;
        break;
      }
    }
  for (uint8_t j = 0; j < c.n; j++) {
    if (bound[j]) continue;
    int8_t pick = -1;
    for (uint8_t u = 0; u < PER_SLOT && pick < 0; u++) if (!used[u] && hasDsp(s.unit[u], c.e[j].kind)) pick = u;
    for (uint8_t u = 0; u < PER_SLOT && pick < 0; u++) if (!used[u]) pick = u;
    c.e[j].unit = (uint8_t)pick;            // PER_SLOT units for at most PER_SLOT effects: one is free
    used[pick] = true;
  }
  bool ok = true;
  uint8_t kept = 0;
  for (uint8_t j = 0; j < c.n; j++) {
    if (!ensure(s.unit[c.e[j].unit], c.e[j].kind, reason)) { ok = false; c.refused++; continue; }
    if (c.e[j].snapshotField && !s.unit[c.e[j].unit].snapshotField) {
      void* raw = heap_caps_malloc(sizeof(SnapshotFieldRun), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      SnapshotFieldRun* run = raw ? new (raw) SnapshotFieldRun() : nullptr;
      __sync_synchronize();
      s.unit[c.e[j].unit].snapshotField = run;
      if (!run) { c.e[j].snapshotField = nullptr; reason = "snapshotField: no PSRAM left"; ok = false; }
    }
    c.e[kept++] = c.e[j];
  }
  c.n = kept;
  portENTER_CRITICAL(&mux);
  s.posted = c;
  s.postedSeq = s.postedSeq + 1;
  portEXIT_CRITICAL(&mux);
  return ok;
}

NIDMI_COLD bool setChain(uint8_t slot, const String& params, String& reason) {
  Slot* s = slotOf(slot);
  if (!s) return false;
  /* The chains a cue makes live off the stack, under the writers' lock (§451): loopTask's 8 KB held three of
   * them (~7 KB) when it applied a cue, and a jump that waited for its externals (one call deeper) overflowed. */
  lockWriters();
  static Chain& c = psramArray<Chain, 1>()[0];   // PSRAM, as post()'s (§478)
  parse(params, c);
  const uint8_t said = c.refused, lost = c.lost;
  const String why = Modules::refusedSaid("effet", c.unknown, c.over, PER_SLOT);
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

inline bool runs(uint8_t kind) { return kind > NONE && kind <= KINDS && !(dropped & (1ull << (kind - 1))); }

/* THE SNAPSHOT FIELD, one block: the effect's settings asked every STEP while its place moves, glided in between. A choice
 * votes, and changes when the vote does. `now_`: all at once, an effect that begins. */
void snapshotFieldStep(const Modules::Module* m, void* h, const Entry& x, SnapshotFieldRun& run, bool now_ = false) {
  const SnapshotField::Def& d = x.snapshotField->d;
  if (now_ || !run.left) {
    if (!now_ && !run.due && !SnapshotField::awake(d, run.s, run.n, run.t)) return;
    float f[SnapshotField::GOV_MAX], c[SnapshotField::GOV_MAX];
    SnapshotField::felt(d, run.s, run.n, run.t, f, false, SnapshotFields::centers(d, x.p, x.held, c));
    for (uint8_t i = 0; i < d.n; i++) {
      const uint8_t a = d.at[i];
      const float v = SnapshotField::realOf(d, i, f[i]);
      run.goal[a] = v;
      if (now_ || (d.flag[i] != 'a' && v != run.now[a])) { m->set(h, a, v); run.now[a] = v; }
    }
    run.due = false;
    run.left = now_ ? 0 : SnapshotFields::STEP;
    if (now_) return;
  }
  for (uint8_t i = 0; i < d.n; i++) {
    const uint8_t a = d.at[i];
    if (d.flag[i] != 'a' || run.now[a] == run.goal[a]) continue;
    run.now[a] = run.left == 1 ? run.goal[a] : run.now[a] + (run.goal[a] - run.now[a]) / (float)run.left;
    m->set(h, a, run.now[a]);
  }
  run.left--;
}

/* One effect on a sum, in place — and what it cost (§231). Its block's envelope (§272) is its
 * wet/dry mix at constant power: wet e, dry √(1 − e²), e glided over the block; neutral, the
 * effect alone, as before. */
void run(uint8_t slot, Unit& u, const Entry& x, float* l, float* r, size_t frames) {
  const uint8_t kind = x.kind;
  float* in[2]  = {l, r};
  float* out[2] = {tmpL, tmpR};
  const Modules::Module* m = moduleOf(kind);
  void* d = hasDsp(u, kind) ? u.dsp[kind - 1] : nullptr;
  if (!m || !d) return;
  const uint32_t t = ESP.getCycleCount();
  if (x.snapshotField) {
    u.snapshotField->advance(frames, AudioEngine::SAMPLE_RATE, x.hand);
    snapshotFieldStep(m, d, x, *u.snapshotField);
  }
  m->compute(d, (int)frames, in, out);
  if (m->busCount && m->read) {
    for (uint8_t i = 0; i < m->busCount && i < Modules::BUS_MAX; i++) busVal[kind - 1][i] = m->read(d, i);
    busTick[kind - 1] = busTick[kind - 1] + 1;
  }
  float e0, de, pl, pr;
  AudioEngine::blockRamp(slot, u.bloc, e0, de);
  /* Its pan (§391): a balance of what it gives — the wet signal. */
  AudioEngine::blockPan(slot, u.bloc, pl, pr);
  if (pl != 1.0f || pr != 1.0f)
    for (size_t i = 0; i < frames; i++) { tmpL[i] *= pl; tmpR[i] *= pr; }
  if (e0 >= 1.0f && de == 0.0f) {
    memcpy(l, tmpL, frames * sizeof(float));
    memcpy(r, tmpR, frames * sizeof(float));
  } else {
    const float e1 = e0 + de * float(frames);
    const float d0 = sqrtf(fmaxf(0.0f, 1.0f - e0 * e0)), d1 = sqrtf(fmaxf(0.0f, 1.0f - e1 * e1));
    const float dd = (d1 - d0) / float(frames);
    float w = e0, d = d0;
    for (size_t i = 0; i < frames; i++, w += de, d += dd) {
      l[i] = l[i] * d + tmpL[i] * w;
      r[i] = r[i] * d + tmpR[i] * w;
    }
  }
  const uint32_t dt = ESP.getCycleCount() - t;
  ProcessCosts::note(ProcessCosts::FX + (kind - 1), dt, (uint32_t)frames);
  BlockLoads::add(1, u.bloc, dt);        // its block's load, live (§235)
}

}  // namespace

bool configureFromCue(uint8_t slot, const String& params, String& reason) {
  dropped = 0;                // a new cue: what the guard dropped may come back
  return setChain(slot, params, reason);
}

bool applyKeys(uint8_t slot, const String& params, String& reason) { return setChain(slot, params, reason); }

void off(uint8_t slot) {
  Slot* s = slotOf(slot);
  if (!s) return;
  portENTER_CRITICAL(&mux);
  s->posted = Chain();
  s->postedSeq = s->postedSeq + 1;
  portEXIT_CRITICAL(&mux);
}

/* The place of the snapshot fields, held live: names of their own, an instrument's in the same group has "snapshot_field_x". */
static uint8_t handOf(const char* name) { return SnapshotFields::axisOf(name, "fxsnapshot_field_"); }

NIDMI_COLD bool setParam(const char* name, float value, uint8_t mask, uint8_t group, uint32_t bloc) {
  if (const uint8_t axis = handOf(name)) {
    portENTER_CRITICAL(&mux);
    for (uint8_t s = 0; s < SLOTS; s++) {
      if (!(mask & (1u << s))) continue;
      Chain& c = slots[s].posted;
      bool any = false;
      for (uint8_t j = 0; j < c.n; j++) {
        Entry& x = c.e[j];
        if (!x.snapshotField || (group && x.group != group) || (bloc && x.bloc != bloc)) continue;
        x.hand.hold(x.snapshotField, axis, value);
        any = true;
      }
      if (any) slots[s].postedSeq = slots[s].postedSeq + 1;
    }
    portEXIT_CRITICAL(&mux);
    return true;
  }
  uint8_t mi = 0, i = 0;
  if (!Modules::findParam(name, mi, i)) return false;
  const uint8_t kind = mi + 1;
  const float v = clampTo(value, Modules::fxAt(mi)->params[i]);
  portENTER_CRITICAL(&mux);
  for (uint8_t s = 0; s < SLOTS; s++) {
    if (!(mask & (1u << s))) continue;
    Chain& c = slots[s].posted;
    bool any = false;
    for (uint8_t j = 0; j < c.n; j++)
      if (c.e[j].kind == kind && (group == 0 || c.e[j].group == group) && (bloc == 0 || c.e[j].bloc == bloc)) {
        c.e[j].p[i] = v; any = true;
        if (c.e[j].snapshotField) c.e[j].held |= 1ull << i;
      }
    if (any) slots[s].postedSeq = slots[s].postedSeq + 1;
  }
  portEXIT_CRITICAL(&mux);
  return true;
}

bool isParam(const char* name) {
  uint8_t mi, i;
  return handOf(name) || Modules::findParam(name, mi, i);
}

bool inOctaves(const char* name) {
  uint8_t mi, i;
  return Modules::findParam(name, mi, i) && Modules::fxAt(mi)->params[i].octaves;
}

/* The parameter that is given the MIDI messages themselves (Module.h, MIDI_PARAM), -1 none. */
static int8_t midiParamOf(const Modules::Module* m) {
  for (uint8_t i = 0; m && i < m->paramCount; i++) if (!strcmp(m->params[i].id, Modules::MIDI_PARAM)) return (int8_t)i;
  return -1;
}
/* A unit is left: a module that may hold notes outside lets them go. */
static void leave(Unit& u) {
  const Modules::Module* m = u.kind != NONE && u.midi >= 0 ? moduleOf(u.kind) : nullptr;
  if (m && hasDsp(u, u.kind)) m->clear(u.dsp[u.kind - 1]);
}

void message(uint8_t slot, uint8_t group, uint8_t status, uint8_t a, uint8_t b) {
  Slot* s = slotOf(slot);
  if (!s) return;
  for (uint8_t j = 0; j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    Unit& u = s->unit[x.unit];
    if (u.midi < 0 || u.kind != x.kind || !hasDsp(u, x.kind)) continue;
    if (group != AudioEngine::GROUP_ALL && x.group != group) continue;     // each group has its own walk (§222), the MIX zone's too
    if (const Modules::Module* m = moduleOf(x.kind)) m->set(u.dsp[x.kind - 1], (uint8_t)u.midi, Modules::midiPacked(status, a, b));
  }
}

void struck(uint8_t slot, uint8_t group, uint8_t note, uint8_t velocity) {
  Slot* s = slotOf(slot);
  if (!s || !velocity) return;
  for (uint8_t j = 0; j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    Unit& u = s->unit[x.unit];
    if (!x.snapshotField || !u.snapshotField || u.kind != x.kind) continue;
    SnapshotFieldRun& run = *u.snapshotField;
    if (x.group == s->running.mixGroup) {
      if (run.lastNote == note && run.lastAt == run.t) continue;             // the same note, another group's
      run.lastNote = note; run.lastAt = run.t;
    } else if (group != AudioEngine::GROUP_ALL && x.group != group) continue;
    SnapshotField::strike(x.snapshotField->d, run.s, (float)velocity / 127.0f, run.t);
  }
}

NIDMI_COLD uint8_t spots(uint8_t slot, SnapshotFields::Spot* out, uint8_t max) {
  const Slot* s = slotOf(slot);
  if (!s) return 0;
  bool any = false;
  for (uint8_t j = 0; j < s->running.n; j++) any |= s->running.e[j].snapshotField != nullptr;
  /* No snapshot field of the pool is written meanwhile; a writer at work: next time (Instruments::spots). */
  if (!any || !writers || xSemaphoreTake(writers, 0) != pdTRUE) return 0;
  uint8_t n = 0;
  for (uint8_t j = 0; j < s->running.n && n + 2 <= max; j++) {
    const Entry& x = s->running.e[j];
    const Unit& u = s->unit[x.unit];
    const SnapshotFields::Def* d = x.snapshotField;
    if (!d || !u.snapshotField || u.kind != x.kind || !SnapshotField::awake(d->d, u.snapshotField->s, u.snapshotField->n, u.snapshotField->t)) continue;
    const SnapshotField::Pt p = SnapshotField::where(d->d, u.snapshotField->s, u.snapshotField->n, u.snapshotField->t), b = SnapshotField::base(d->d, u.snapshotField->s, u.snapshotField->t);
    out[n++] = {x.bloc, 0, p.x, p.y};
    out[n++] = {x.bloc, 255, b.x, b.y};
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

uint32_t midiGroups(uint8_t slot) {
  const Slot* s = slotOf(slot);
  uint32_t g = 0;
  for (uint8_t j = 0; s && j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    if (s->unit[x.unit].midi >= 0 && x.group <= AudioEngine::GROUP_MAX) g |= 1u << x.group;
  }
  return g;
}

void beginBlock(uint8_t slot) {
  Slot* s = slotOf(slot);
  if (!s || s->postedSeq == s->runningSeq) return;
  portENTER_CRITICAL(&mux);
  s->running = s->posted;
  s->runningSeq = s->postedSeq;
  portEXIT_CRITICAL(&mux);
  bool held[PER_SLOT] = {};
  for (uint8_t j = 0; j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    Unit& u = s->unit[x.unit];
    held[x.unit] = true;
    const Modules::Module* m = moduleOf(x.kind);
    if (!m || !hasDsp(u, x.kind)) continue;
    void* d = u.dsp[x.kind - 1];
    const bool fresh = u.kind != x.kind || u.bloc != x.bloc;
    if (fresh) {                                          // another block here: from silence
      if (u.kind != x.kind) leave(u);
      m->clear(d);
      u.kind = x.kind;
      u.bloc = x.bloc;
      u.midi = midiParamOf(m);
    }
    for (uint8_t i = 0; i < m->paramCount; i++) if ((int8_t)i != u.midi && !SnapshotFields::governs(x.snapshotField, i)) m->set(d, i, x.p[i]);
    if (x.snapshotField) {
      SnapshotFieldRun& run = *u.snapshotField;
      if (fresh) { run = SnapshotFieldRun(); run.s.seed = esp_random() | 1u; }
      run.adopt(x.snapshotField, x.hand);
      if (run.seen != x.snapshotField) {                        // another snapshot field, or none before: what it did not govern is as the block says
        for (uint8_t i = 0; i < m->paramCount; i++) if (!run.seen || !SnapshotFields::governs(run.seen, i)) run.now[i] = run.goal[i] = x.p[i];
        run.seen = x.snapshotField;
      }
      run.due = true;
      if (fresh) snapshotFieldStep(m, d, x, run, true);
    } else if (u.snapshotField) u.snapshotField->seen = nullptr;
  }
  for (uint8_t u = 0; u < PER_SLOT; u++)
    if (!held[u]) { leave(s->unit[u]); s->unit[u].kind = NONE; s->unit[u].bloc = 0; s->unit[u].midi = -1; }   // a block that comes back starts from silence
}

uint32_t groupMask(uint8_t slot) {
  const Slot* s = slotOf(slot);
  if (!s) return 0;
  uint32_t m = 0;
  for (uint8_t j = 0; j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    if (x.group != s->running.mixGroup && x.group <= AudioEngine::GROUP_MAX && runs(x.kind)) m |= 1u << x.group;
  }
  return m;
}

void processGroup(uint8_t slot, uint8_t group, float* l, float* r, size_t frames) {
  Slot* s = slotOf(slot);
  if (!s || frames > MAX_FRAMES || group == s->running.mixGroup) return;
  for (uint8_t j = 0; j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    if (x.group == group && runs(x.kind)) run(slot, s->unit[x.unit], x, l, r, frames);
  }
}

void processMix(uint8_t slot, float* l, float* r, size_t frames) {
  Slot* s = slotOf(slot);
  if (!s || frames > MAX_FRAMES || s->running.mixGroup == NO_GROUP) return;
  for (uint8_t j = 0; j < s->running.n; j++) {
    const Entry& x = s->running.e[j];
    if (x.group == s->running.mixGroup && runs(x.kind)) run(slot, s->unit[x.unit], x, l, r, frames);
  }
}

NIDMI_COLD void clear(uint8_t slot) {
  Slot* s = slotOf(slot);
  if (!s) return;
  for (Unit& u : s->unit) {
    for (uint8_t k = 0; k < KINDS; k++) if (u.dsp[k]) if (const Modules::Module* m = Modules::fxAt(k)) m->clear(u.dsp[k]);
    u.kind = NONE;
    u.bloc = 0;
    u.midi = -1;
  }
}

void startBackground() {
  static portMUX_TYPE once = portMUX_INITIALIZER_UNLOCKED;
  static bool starting = false;
  portENTER_CRITICAL(&once);
  const bool mine = !starting;
  starting = true;
  portEXIT_CRITICAL(&once);
  if (!mine) return;
  if (xTaskCreatePinnedToCore(idleLoop, "fx-idle", 4096, nullptr, 1, &idleTask, 0) != pdPASS) {
    idleTask = nullptr;
    starting = false;
    Serial.println("[fx] la tâche de fond des modules n'a pas démarré");
  }
}

NIDMI_COLD void shed() {
  /* Of the kinds that run now, the dearest: measured (ProcessCosts), else the heaviest. */
  int8_t pick = -1;
  float worst = -1.0f;
  for (const Slot& s : slots)
    for (uint8_t j = 0; j < s.running.n; j++) {
      const uint8_t kind = s.running.e[j].kind;
      if (!runs(kind)) continue;
      const float mean = ProcessCosts::mean(ProcessCosts::FX + (kind - 1));
      const float cost = mean > 0.0f ? 1e9f + mean : (float)(moduleOf(kind) ? moduleOf(kind)->bytes : 0);
      if (cost > worst) { worst = cost; pick = (int8_t)(kind - 1); }
    }
  if (pick < 0) return;                       // nothing of ours to drop: the overload is elsewhere
  for (Slot& s : slots) for (Unit& u : s.unit) if (u.kind == pick + 1) leave(u);
  dropped = dropped | (1ull << pick);
  Serial.printf("[audio] core 1 over budget: the %s effects dropped until the next cue\n", moduleOf(pick + 1) ? moduleOf(pick + 1)->id : "?");
}

void publishBus() {
  static uint32_t last = 0, seen[KINDS > 0 ? KINDS : 1] = {};
  static float said[KINDS > 0 ? KINDS : 1][Modules::BUS_MAX];
  static bool once[KINDS > 0 ? KINDS : 1] = {};
  const uint32_t now = millis();
  if (now - last < BUS_PERIOD_MS) return;
  last = now;
  for (uint8_t k = 0; k < KINDS; k++) {
    const Modules::Module* m = Modules::fxAt(k);
    if (!m) continue;
    if (!m->busCount || busTick[k] == seen[k]) continue;        // not rendered since: nothing new
    seen[k] = busTick[k];
    for (uint8_t i = 0; i < m->busCount && i < Modules::BUS_MAX; i++) {
      const float v = busVal[k][i];
      if (v != v) continue;                                     // a NaN never reaches a script
      if (once[k] && fabsf(v - said[k][i]) < 1e-4f) continue;   // only what moved
      said[k][i] = v;
      FluxRegistry::update(m->bus[i].name, v);
    }
    once[k] = true;
  }
}

uint32_t bytesOf(const char* kind) {
  const Modules::Module* m = Modules::find(kind);
  return m ? m->bytes : 0;
}

/* THE BACKGROUND LOCK (§431): idleLoop (core 0, priority 1) may be inside a module's idle() when the
 * storage task (core 0, priority 2) unloads that module — its DSP freed, its code unmapped: the card
 * panicked in idleLoop at an external's address while the armed cue was re-armed every 100 ms. The
 * one who frees a module's DSP holds this lock; idleLoop holds it for each round. A mutex: the waiting
 * writer lends its priority. */
SemaphoreHandle_t backgroundMutex() {
  static SemaphoreHandle_t m = xSemaphoreCreateMutex();
  return m;
}
void lockBackground() { xSemaphoreTake(backgroundMutex(), portMAX_DELAY); }
void unlockBackground() { xSemaphoreGive(backgroundMutex()); }

uint32_t psramBytes() {
  uint32_t n = 0;
  for (const Slot& s : slots)
    for (const Unit& u : s.unit)
      for (uint8_t k = 0; k < KINDS; k++) if (u.dsp[k] && Modules::fxAt(k)) n += Modules::fxAt(k)->bytes;
  return n;
}

NIDMI_COLD bool releaseKind(uint8_t kind) {
  if (kind <= NONE || kind > KINDS) return true;
  BackgroundLock bg;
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
        if (void*& d = u.dsp[kind - 1]) { heap_caps_free(d); d = nullptr; }
  }
  unlockWriters();
  return !used;
}

NIDMI_COLD String status(uint8_t slot) {
  const Slot* s = slotOf(slot);
  if (!s) return "null";
  Chain c;
  portENTER_CRITICAL(&mux);
  c = s->posted;
  portEXIT_CRITICAL(&mux);
  String j = "{\"chain\":[";
  char b[96];
  for (uint8_t i = 0; i < c.n; i++) {
    const Entry& x = c.e[i];
    const Modules::Module* m = moduleOf(x.kind);
    if (!m) continue;
    snprintf(b, sizeof b, "%s{\"kind\":\"%s\",\"bloc\":%lu,\"group\":%u", i ? "," : "", m->id,
             (unsigned long)x.bloc, (unsigned)x.group);
    j += b;
    /* Its settings apart, under "params": a setting named as a field of the entry ("kind") hid it (§430). */
    j += ",\"params\":{";
    for (uint8_t k = 0; k < m->paramCount; k++) {
      snprintf(b, sizeof b, "%s\"%s\":%.3f", k ? "," : "", m->params[k].id, x.p[k]);
      j += b;
    }
    j += "}";
    if (x.snapshotField) {
      snprintf(b, sizeof b, ",\"snapshotField\":{\"snapshots\":%u,\"settings\":%u,\"held\":%s}", (unsigned)x.snapshotField->d.snapshots,
               (unsigned)x.snapshotField->d.n, x.hand.on ? "true" : "false");
      j += b;
    }
    j += "}";
  }
  uint32_t bytes = 0;
  for (const Unit& u : s->unit)
    for (uint8_t k = 0; k < KINDS; k++) if (u.dsp[k] && Modules::fxAt(k)) bytes += Modules::fxAt(k)->bytes;
  j += "],\"dropped\":[";
  bool first = true;
  for (uint8_t k = 0; k < KINDS; k++)
    if (dropped & (1ull << k)) { j += first ? "\"" : ",\""; j += Modules::fxAt(k) ? Modules::fxAt(k)->id : "?"; j += "\""; first = false; }
  snprintf(b, sizeof b, "],\"mix\":%s,\"max\":%u,\"refused\":%u,\"bytes\":%lu}",
           c.mixGroup == NO_GROUP ? "null" : String(c.mixGroup).c_str(), (unsigned)PER_SLOT,
           (unsigned)c.refused, (unsigned long)bytes);
  j += b;
  return j;
}

}  // namespace Effects
