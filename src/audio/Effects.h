#pragma once
/* THE EFFECTS OF THE CARD (MESURES §209-210, §230, §284): the MODULES this firmware carries
 * (src/audio/modules/<id>/, the registry generated from a recipe — today a low-pass and a light
 * reverb, both Faust), placed as in the web version — an FX track treats the SUM of its
 * group's instruments, and an FX of the MIX zone the sum of all the groups:
 *
 *   group 1's instruments ─ + ─ its FX, in track order ─┐
 *   group 2's instruments ─ + ─ its FX, in track order ─┼─ + ─ the MIX zone's FX ─ envelope ─ out
 *   instruments of a group without FX, of no group ─────┘
 *
 * Per cue slot (§212) a CHAIN of at most PER_SLOT effects. The cue says it (engine -2):
 *   fx=<module>:<block>:<group>:<setting 1>:<setting 2>…,…   (settings in module.json order)
 *   e.g. fx=low-pass:<block>:<group>:<cutoff>:<q>,ambience:<block>:<group>:<wet>:<decay>:<damp>
 *   fxmix=<the MIX zone's group>
 * in the order the signal takes them; the group is the app's rank (1 for the first group, the
 * MIX zone after them — the numbering of the instruments' grp= and of the learnt-CC table, §221).
 *   snapshotField=<block>~…,…   (SnapshotFieldCore.h) snapshots of an effect's settings and a place that moves among them — fixed,
 *   along a path, wandering, held by hand ("fxsnapshot_field_x", "fxsnapshot_field_y") —, its spring pushed by the notes of the group
 *   (of every group, for the MIX zone). One effect has one set of settings: no note has its own, as an instrument's do.
 * A cue without `fx` has no effect. Live: POST /api/audio/fx, the same two keys — the whole
 * chain of the cue that plays. A learnt CC (CcMap, §228) moves the effects of its kind in the
 * FX block's group, by its card name: the module's prefix, "_", the parameter ("lp_cutoff").
 *
 * Writers (the cue, the route, a CC) post a chain; the audio task adopts it at the start of a
 * block. An effect that stays the same block keeps its state — removing a neighbour does not
 * cut its tail; another block in its place starts from silence.
 *
 * Memory: each effect's DSP in PSRAM, allocated the first time a chain needs it and kept — a
 * low-pass ~100 B, a reverb 18 KB; it costs the same there as in internal RAM (it fits in the
 * cache, §209). Measured on core 1: reverb 360-730 cycles/sample (7-15 % of the budget); the
 * low-pass 230-310 (5-6 %) — a state-variable filter since §229 (the biquad went unstable near
 * 20 Hz and killed the cue's sound). Four reverbs in a cue: up to 60 % of core 1 — the guard
 * (shed) drops the dearest kind measured, then the next, until the next cue. */
#include <Arduino.h>
#include "SnapshotFields.h"

namespace Effects {

/* ONE CHAIN PER CUE SLOT (§212): during a cross-fade the leaving cue keeps its effects while
 * the arriving cue has its own — AudioEngine::CUE_SLOTS of them. */
constexpr uint8_t SLOTS = 2;
/* SIXTEEN EFFECTS PER CUE (§431; four until then, §230): what bounds a cue is core 1's budget, which
 * the guard (shed) keeps and the app says before playing — a count told a noise generator from a
 * reverb no better than a dice. A seventeenth is refused, and said. The chains live in PSRAM. */
constexpr uint8_t PER_SLOT = 16;

// ── Any task: the cue, the route, the scripts ────────────────────────────────
/* The cue's chain in `slot`, from its parameter string (the keys above). Allocates the PSRAM
 * its effects need the first time; false + reason if one of them was refused (the others run). */
bool configureFromCue(uint8_t slot, const String& params, String& reason);
void off(uint8_t slot);                      // no effect in that slot
/* One parameter, live, in the slots of `slots` (a bit each), on the effects of its kind in
 * `group` (0: every group) — or of `bloc` alone (0: any), an envelope's (§271): its card name,
 * "lp_cutoff" (Hz), "rv_wet" (0..1)… — a learnt CC moves the effects of
 * the cue whose branch it came out of (§212, §228). False: unknown name. */
bool setParam(const char* name, float value, uint8_t slots = 0xFF, uint8_t group = 0, uint32_t bloc = 0);
/* Is `name` one of setParam's? The CC table asks (§228): such a target is an effect's. */
bool isParam(const char* name);
/* Does that parameter move by octaves? The cutoff does — the app's slider is `log` (§228): a
 * CC spread linearly put the whole useful register in the first tenth of the knob. */
bool inOctaves(const char* name);
/* The chain of the cue that plays, live (POST /api/audio/fx): `fx` and `fxmix`, as a cue says them. */
bool applyKeys(uint8_t slot, const String& params, String& reason);
String status(uint8_t slot);                 // JSON for /api/audio/status and the route
uint32_t psramBytes();                       // the effects allocated, kept once allocated (§217)
uint32_t bytesOf(const char* kind);          // what one effect of `kind` holds in PSRAM, 0 unknown (§235)
/* The loop, every turn: what the modules SAY (§380 — module.json "bus", a follower's envelope),
 * into the scripts' registry as r("<id>.<output>"), at most every BUS_PERIOD_MS, only what moved. */
/* Where the effects that move are on their snapshot fields (NIDMI_SNAPSHOT_FIELD): how many. */
uint8_t spots(uint8_t slot, SnapshotFields::Spot* out, uint8_t max);
/* The settings a CC or an automation holds on the snapshot fields of `slot`'s effects. */
uint8_t held(uint8_t slot, SnapshotFields::Held* out, uint8_t max);
constexpr uint32_t BUS_PERIOD_MS = 10;
void publishBus();

// ── Audio task ───────────────────────────────────────────────────────────────
/* At the start of the slot's block: the chain a writer posted is adopted, whole. */
void beginBlock(uint8_t slot);
/* One MIDI message as it is (Module.h, midiPacked) for the effects of `group` that hear them; the groups that have one. */
void message(uint8_t slot, uint8_t group, uint8_t status, uint8_t a, uint8_t b);
uint32_t midiGroups(uint8_t slot);
/* A note struck in `group`: it pushes the place of the effects that have a snapshot field there. */
void struck(uint8_t slot, uint8_t group, uint8_t note, uint8_t velocity);
/* The groups (bit g) whose sum goes through effects of their own — the MIX zone's not among
 * them: their instruments are summed apart, then processGroup. */
uint32_t groupMask(uint8_t slot);
/* That group's effects, in their order, on its sum — in place. */
void processGroup(uint8_t slot, uint8_t group, float* l, float* r, size_t frames);
/* The MIX zone's effects on the slot's mix (every group summed) — in place. */
void processMix(uint8_t slot, float* l, float* r, size_t frames);
/* The slot is emptied (its Release over, or cut): what its effects still hold goes — the next
 * cue in that slot starts from silence. */
void clear(uint8_t slot);
/* The guard (AudioEngine): core 1 is over budget — drop the dearest kind of effect that runs
 * (measured by ProcessCosts; the heaviest in PSRAM when nothing is measured), until the next cue. */
void shed();
/* THE BACKGROUND WORK of the modules (§387, Module.h idle()): the task of core 0 that runs it —
 * effects and instruments — started by the first DSP built of a module that has one (a writer). */
void startBackground();

/* Free the DSPs of `kind` (a place of the registry, + 1) — before an external (§397) is
 * replaced or removed. False, nothing freed, while a cue of either slot still holds that kind. */
bool releaseKind(uint8_t kind);
/* The background lock (§431): whoever frees a module's DSP holds it, so that the background task
 * (idle()) never runs a freed DSP or an unloaded external's code. Never from the audio task. */
void lockBackground();
void unlockBackground();
struct BackgroundLock { BackgroundLock() { lockBackground(); } ~BackgroundLock() { unlockBackground(); } };

}  // namespace Effects
