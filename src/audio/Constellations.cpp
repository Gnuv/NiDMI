/* THE CONSTELLATIONS OF A CUE — see Constellations.h. At the build's -Os, unlike the kernels here: a note struck, a few
 * followed a block — and -O3 took 24 KB more of an image whose base must hold in a XIAO's slot. */
#include <new>
#include "Constellations.h"

#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "AudioEngine.h"
#include "ConstellationCore.h"
#include "PsramArray.h"

namespace Constellations {
namespace {

constexpr uint8_t SLOTS = AudioEngine::CUE_SLOTS;
constexpr float   RING = 12.0f, SHOWN = 1.5f;      // s after its release: followed, shown
using SnapshotFields::Def;
using SnapshotFields::STEP;

struct Entry {
  const Def*           def = nullptr;
  uint32_t             bloc = 0;
  SnapshotFields::Hand hand;
};
struct Set { Entry e[RACKS]; };

struct Followed {
  uint32_t            tag = 0;                      // serial * NOTES + its place in the ring; 0: none
  uint8_t             note = 0, channel = 0, chosen = 0;
  int8_t              loudest = 0;
  double              at = 0.0, off = -1.0;         // off < 0: held
  SnapshotField::Note spot;
  SnapshotField::Pt   where;
  float               g[Constellation::AURAS_MAX] = {};
};
/* The audio task's only: what a rack remembers while it plays. */
struct Run {
  uint32_t              bloc = 0;
  Constellation::Rack   rack = {};
  SnapshotFields::Clock clock;
  Followed              f[NOTES];
  uint8_t               next = 0, turn = 0;
  int8_t                struck = -1;                // the note of this event, once it landed
  uint8_t               moved = 0;                  // blocks for which every note is asked: the text or the hand changed
  SnapshotField::Pt     place;
  volatile bool         led = false;                // its place moves or is held: shown even without a note
  bool                  said = false;               // loopTask's
};
struct Slot {
  Set               posted, running;
  volatile uint32_t postedSeq = 0;
  uint32_t          runningSeq = 0;
  Run               run[RACKS];
};
Slot (&slots)[SLOTS] = psramArray<Slot, SLOTS>();

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
SemaphoreHandle_t writers() { static SemaphoreHandle_t m = xSemaphoreCreateMutex(); return m; }
uint32_t serial = 0;                                // over every rack: a voice handed to another slot finds no other's note
uint8_t  evNote = 0, evVelocity = 0, evChannel = 0;

uint8_t moduleOf(uint32_t bloc) { return (uint8_t)(bloc / RACK_STRIDE); }

Def* freeDef(const Set& c) {
  static Def* pool[2 * SLOTS * RACKS + RACKS] = {};
  return SnapshotFields::freeOne(pool, [&](const Def* p) {
    bool used = false;
    for (const Entry& e : c.e) used |= e.def == p;
    portENTER_CRITICAL(&mux);
    for (const Slot& s : slots) for (uint8_t j = 0; j < RACKS; j++) used |= s.posted.e[j].def == p || s.running.e[j].def == p;
    portEXIT_CRITICAL(&mux);
    return used;
  });
}

/* Its gains at its point, among those chosen when it was struck. */
void weigh(const Run& r, Followed& f, const float* shares) {
  Constellation::gains(r.rack, shares, f.chosen, f.g, f.loudest);
  for (uint8_t k = 0; k < r.rack.n; k++) if (f.g[k] > f.g[f.loudest]) f.loudest = (int8_t)k;
}
/* The note of this event lands. */
void strike(const Def& def, Run& r) {
  const double t = r.clock.t;
  const uint8_t at = r.next;
  r.next = (uint8_t)((r.next + 1) % NOTES);
  Followed& f = r.f[at];
  f = Followed();
  if (++serial > UINT32_MAX / NOTES - 1) serial = 1;
  f.note = evNote; f.channel = evChannel; f.at = t;
  SnapshotField::land(def.d, r.clock.s, f.spot, evNote, (float)evVelocity / 127.0f, t);
  f.where = SnapshotField::where(def.d, r.clock.s, f.spot, t);
  float o[Constellation::AURAS_MAX];
  Constellation::shares(r.rack, f.where, o);
  f.chosen = Constellation::cast(r.rack, o, SnapshotField::rand01(r.clock.s));
  weigh(r, f, o);
  f.tag = serial * NOTES + at;
  r.struck = (int8_t)at;
}
bool sameInstruments(const Constellation::Rack& a, const Constellation::Rack& b) {
  if (a.n != b.n) return false;
  for (uint8_t k = 0; k < a.n; k++) if (a.a[k].module != b.a[k].module) return false;
  return true;
}

}  // namespace

bool configureFromCue(uint8_t slot, const String& params, String& reason) {
  if (slot >= SLOTS) return false;
  uint8_t lost = 0;
  xSemaphoreTake(writers(), portMAX_DELAY);
  static Set &c = psramArray<Set, 1>()[0], &out = psramArray<Set, 1>()[0];
  c = Set(); out = Set();
  uint8_t n = 0;
  SnapshotFields::each(params, [&](uint32_t bloc, const char* text, uint32_t len) {
    if (!len) return;
    if (n >= RACKS) { lost++; return; }
    Def* d = freeDef(c);
    static Constellation::Rack r;
    if (d && bloc && SnapshotField::decode(text, len, Constellation::SETTINGS, Constellation::SETTINGS_COUNT, d->d) && Constellation::rackOf(d->d, r)) {
      c.e[n].def = d; c.e[n].bloc = bloc; n++;
    } else lost++;
  }, "constellation=");
  /* Each in the place its rack has already: its notes go on, a hand that holds it too. */
  Slot& s = slots[slot];
  bool taken[RACKS] = {}, put[RACKS] = {};
  for (uint8_t j = 0; j < n; j++)
    for (uint8_t k = 0; k < RACKS; k++)
      if (s.posted.e[k].def && s.posted.e[k].bloc == c.e[j].bloc && !taken[k]) {
        out.e[k] = c.e[j];
        out.e[k].hand.keep(s.posted.e[k].hand, s.posted.e[k].def, c.e[j].def);
        taken[k] = put[j] = true;
        break;
      }
  for (uint8_t j = 0; j < n; j++)
    for (uint8_t k = 0; k < RACKS && !put[j]; k++)
      if (!taken[k]) { out.e[k] = c.e[j]; taken[k] = put[j] = true; }
  portENTER_CRITICAL(&mux);
  s.posted = out;
  s.postedSeq = s.postedSeq + 1;
  portEXIT_CRITICAL(&mux);
  xSemaphoreGive(writers());
  if (lost) reason += String(reason.length() ? "; " : "") + lost + " constellation(s) refused: their racks play as layers";
  return !lost;
}

void off(uint8_t slot) {
  if (slot >= SLOTS) return;
  xSemaphoreTake(writers(), portMAX_DELAY);
  portENTER_CRITICAL(&mux);
  slots[slot].posted = Set();
  slots[slot].postedSeq = slots[slot].postedSeq + 1;
  portEXIT_CRITICAL(&mux);
  xSemaphoreGive(writers());
}

bool isParam(const char* name) { return SnapshotFields::axisOf(name, "constellation_") != 0; }

bool setParam(const char* name, float value, uint8_t mask, uint8_t group, uint32_t bloc) {
  const uint8_t axis = SnapshotFields::axisOf(name, "constellation_");
  if (!axis) return false;
  for (uint8_t s = 0; s < SLOTS; s++) {
    if (!(mask & (1u << s))) continue;
    for (uint8_t j = 0; j < RACKS; j++) {
      Entry& e = slots[s].posted.e[j];
      const uint32_t head = e.bloc;
      if (!head || (bloc && bloc != head) || (group && AudioEngine::rackGroup(s, head) != group)) continue;
      portENTER_CRITICAL(&mux);
      if (e.def && e.bloc == head) { e.hand.hold(e.def, axis, value); slots[s].postedSeq = slots[s].postedSeq + 1; }
      portEXIT_CRITICAL(&mux);
    }
  }
  return true;
}

void event(uint8_t mask, uint8_t channel, uint8_t note, uint8_t velocity) {
  evNote = note; evVelocity = velocity; evChannel = channel;
  for (uint8_t s = 0; s < SLOTS; s++) {
    if (!(mask & (1u << s))) continue;
    for (Run& r : slots[s].run) {
      r.struck = -1;
      if (velocity || !r.bloc) continue;
      for (Followed& f : r.f)
        if (f.tag && f.off < 0.0 && f.note == note && (!channel || !f.channel || f.channel == channel)) f.off = r.clock.t;
    }
  }
}

Part part(uint8_t slot, uint32_t bloc) {
  Part p;
  if (slot >= SLOTS || !bloc) return p;
  Slot& s = slots[slot];
  const uint32_t head = bloc % RACK_STRIDE;
  const uint8_t module = moduleOf(bloc);
  for (uint8_t j = 0; j < RACKS; j++) {
    const Entry& e = s.running.e[j];
    Run& r = s.run[j];
    if (!e.def || e.bloc != head || r.bloc != head) continue;
    for (uint8_t k = 0; k < r.rack.n; k++) {
      const Constellation::Aura& a = r.rack.a[k];
      if (a.module != module) continue;
      if (r.struck < 0) strike(e.def[0], r);
      const Followed& f = r.f[r.struck];
      p.plays = f.chosen >> k & 1;
      p.rack = j; p.aura = k; p.tag = f.tag; p.gain = f.g[k];
      p.linked = a.link;
      if (a.link) p.hand = Constellation::inward(a, f.where);
      return p;
    }
    return p;                                       // a module it does not hold: a layer
  }
  return p;
}

bool now(uint8_t slot, Part& p) {
  if (!p.tag || slot >= SLOTS || p.rack >= RACKS) return false;
  const Run& r = slots[slot].run[p.rack];
  const Followed& f = r.f[p.tag % NOTES];
  if (f.tag != p.tag || p.aura >= r.rack.n) return false;
  const Constellation::Aura& a = r.rack.a[p.aura];
  p.gain = f.g[p.aura];
  p.linked = a.link;
  if (a.link) p.hand = Constellation::inward(a, f.where);
  return true;
}

void beginBlock(uint8_t slot, size_t frames, float rate, Moved moved) {
  if (slot >= SLOTS) return;
  Slot& s = slots[slot];
  if (s.postedSeq != s.runningSeq) {
    portENTER_CRITICAL(&mux);
    s.running = s.posted;
    s.runningSeq = s.postedSeq;
    portEXIT_CRITICAL(&mux);
    for (uint8_t j = 0; j < RACKS; j++) {
      const Entry& e = s.running.e[j];
      Run& r = s.run[j];
      if (!e.def) {
        if (r.bloc) { r.bloc = 0; r.led = false; for (Followed& f : r.f) f.tag = 0; }
        continue;
      }
      Constellation::Rack rack;
      Constellation::rackOf(e.def->d, rack);
      if (r.bloc != e.bloc) {
        const bool said = r.said;
        new (&r) Run;                             // in place: a Run() assigned is 4.7 KB of the audio task's 4 KB of stack (the card panicked)
        r.said = said;
        r.clock.s.seed = esp_random() | 1u;
        r.bloc = e.bloc;
      } else if (!sameInstruments(r.rack, rack)) for (Followed& f : r.f) f.tag = 0;     // the auras are no longer the same ones
      r.rack = rack;
      r.clock.adopt(e.def, e.hand);
      r.moved = STEP;
    }
  }
  for (uint8_t j = 0; j < RACKS; j++) {
    const Entry& e = s.running.e[j];
    Run& r = s.run[j];
    if (!e.def) continue;
    r.clock.advance(frames, rate, e.hand);
    const double t = r.clock.t;
    const uint8_t turn = r.turn = (uint8_t)((r.turn + 1) % STEP);
    if (!turn) { r.place = SnapshotField::base(e.def->d, r.clock.s, t); r.led = e.def->d.pmode != 0 || e.hand.on; }
    for (uint8_t i = turn; i < NOTES; i += STEP) {
      Followed& f = r.f[i];
      if (!f.tag) continue;
      if (f.off >= 0.0 && t - f.off > RING) { f.tag = 0; continue; }
      if (!r.moved && !SnapshotField::awake(e.def->d, r.clock.s, f.spot, t)) continue;
      f.where = SnapshotField::where(e.def->d, r.clock.s, f.spot, t);
      float o[Constellation::AURAS_MAX];
      Constellation::shares(r.rack, f.where, o);
      weigh(r, f, o);
      for (uint8_t k = 0; k < r.rack.n; k++)
        if (f.chosen >> k & 1) moved(slot, r.rack.a[k].module * RACK_STRIDE + r.bloc, f.tag, f.g[k]);
    }
    if (r.moved) r.moved--;
  }
}

uint8_t spots(uint8_t slot, SnapshotFields::Spot* out, uint8_t max) {
  if (slot >= SLOTS || AudioEngine::etatSlot(slot) == AudioEngine::SLOT_LIBRE) return 0;
  uint8_t n = 0;
  for (Run& r : slots[slot].run) {
    const uint32_t bloc = r.bloc;
    if (!bloc || n >= max) continue;
    const uint8_t first = n;
    const double t = r.clock.t;
    for (uint8_t i = 0; i < NOTES && n + 1 < max; i++) {
      const Followed& f = r.f[i];
      if (f.tag && (f.off < 0.0 ? t - f.at < RING : t - f.off < SHOWN)) out[n++] = {bloc, i, f.where.x, f.where.y};
    }
    const bool any = n > first;
    if (any || r.led || r.said) out[n++] = {bloc, 255, r.place.x, r.place.y};     // once more after the last note: none is left
    r.said = any;
  }
  return n;
}

String status(uint8_t slot) {
  String j = "[";
  if (slot < SLOTS)
    for (const Run& r : slots[slot].run) {
      if (!r.bloc) continue;
      uint8_t held = 0;
      for (const Followed& f : r.f) held += f.tag && f.off < 0.0;
      char b[112];
      snprintf(b, sizeof b, "%s{\"bloc\":%lu,\"auras\":%u,\"notes\":%u,\"x\":%.3f,\"y\":%.3f}", j.length() > 1 ? "," : "",
               (unsigned long)r.bloc, (unsigned)r.rack.n, (unsigned)held, r.place.x, r.place.y);
      j += b;
    }
  return j + "]";
}

}  // namespace Constellations
