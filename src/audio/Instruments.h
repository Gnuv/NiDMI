#pragma once
/* THE INSTRUMENT MODULES OF THE CARD (MESURES §378): the instruments the registry carries
 * (src/audio/modules/<id>/, role "inst" — a Faust VOICE: no input, one or two outputs, and the
 * Faust convention's freq, gate and gain sliders, the note). The card plays `voices` of them per
 * block, beside the sampler and the kits, in the lane of the block's group
 * (Effects.h's picture: an instrument of a group with FX goes into that group's sum).
 *
 * The cue says them (engine -2), at most PER_SLOT per cue slot (§212):
 *   inst=<module>:<block>:<group>:<channel>:<voices>:<gain>:<setting 1>:<setting 2>…,…
 *   instdata=<block>:<path>,…   the file a block's module reads (§448: a mold's model, /mold/…)
 *   snapshotField=<block>~…,…           the snapshots a block's notes fall among (SnapshotFieldCore.h): each note its own settings
 * (settings in module.json order; channel 0 = all; gain the block's, faders included). A cue
 * without `inst` has no instrument module. Live: the block's fader (fixerGainBloc), a learnt CC
 * or an automation by the card name of a parameter (<prefix>_<param>, "sin_attack").
 *
 * Writers (the cue, a CC, the fader) post; the audio task adopts what was posted at the start
 * of a block, and alone touches the voices: notes, renders, the voices' states. A NOTE takes a
 * free voice of its block, else the one this note already plays, else the oldest — which is
 * closed for one block (2.5 ms) and opened again, so that the envelope starts over. A voice
 * whose gate is closed and whose output stayed under -100 dB for 40 blocks is free again, and
 * costs nothing more. Over budget, the guard of core 1 takes voices away (shed, §383).
 *
 * Memory: each voice's DSP in PSRAM, allocated the first time a cue needs it, kept (like the
 * effects: never freed — the audio task may hold it). Costs measured per voice (ProcessCosts,
 * INST + i, "per": "voice"), and per block (BlockLoads).
 *
 * Not yet: an instrument block that goes on from the leaving cue to the arriving one starts over
 * in the arriving slot (the leaving one keeps its ringing voices through its Release) — the kits
 * are handed over (§238), these not yet. */
#include <Arduino.h>
#include "SnapshotFields.h"

namespace Instruments {

constexpr uint8_t SLOTS = 2;          // AudioEngine::CUE_SLOTS
constexpr uint8_t PER_SLOT = 8;       // instrument modules per cue (two until §431: the budget decides, the guard keeps it)
constexpr uint8_t VOICES_MAX = 8;     // per block (modulelib.VOICES_MAX)

// ── Any task: the cue, the routes, the CC table ──────────────────────────────
/* The slot's instruments from the cue's parameter string (`inst`). Allocates the PSRAM their
 * voices need the first time; false + reason if one was refused (the others play). */
bool configureFromCue(uint8_t slot, const String& params, String& reason);
void off(uint8_t slot);
/* One parameter, by its card name ("sin_attack"), in the slots of `slots`, on the instruments of
 * its kind in `group` (0: all) or of `bloc` alone (0: any). False: unknown name. */
bool setParam(const char* name, float value, uint8_t slots = 0xFF, uint8_t group = 0, uint32_t bloc = 0);
/* "snapshot_field_x" (0..1.6) and "snapshot_field_y" (0..1) too: the place of the blocks' snapshot fields, held live — a CC, an automation. */
bool isParam(const char* name);
bool inOctaves(const char* name);
/* The fader of a block (every slot, or `slot` alone): its gain, glided. How many it reached. */
uint8_t setBlockGain(uint32_t bloc, float gain, int8_t slot = -1);
/* Does the slot hold an instrument module (posted)? — the reader is "ready" (lecteurPret). */
bool armed(uint8_t slot);
/* The groups (bit g) of the slot's instruments (AudioEngine::instrumentGroups). */
uint32_t groups(uint8_t slot);
String status(uint8_t slot);          // JSON
/* Where the sounding notes are on their blocks' snapshot fields (NIDMI_SNAPSHOT_FIELD): how many. */
using SnapshotFields::Spot;
uint8_t spots(uint8_t slot, Spot* out, uint8_t max);
/* The settings a CC or an automation holds on the snapshot fields of `slot`'s instruments. */
uint8_t held(uint8_t slot, SnapshotFields::Held* out, uint8_t max);
uint32_t psramBytes();                // the voices allocated, kept once allocated
uint32_t bytesOf(const char* kind);   // what one voice of `kind` holds in PSRAM, 0 unknown

// ── Audio task ───────────────────────────────────────────────────────────────
void beginBlock(uint8_t slot);
/* A note for the slot (velocity 0: its note-off), on the instruments of `group` (GROUP_ALL: all)
 * whose channel listens to `channel`. */
void note(uint8_t slot, uint8_t group, uint8_t channel, uint8_t note, uint8_t velocity);
/* A note's EXPRESSION (MESURES §459, §462), to the voices of the instruments of `group` whose channel listens, set
 * on each VOICE as the module's parameter of that name:
 *   kind 0, "pressure" (0..1): the pressure of `note` (AudioEngine::TOUCH_CHANNEL: of every held note of the
 *     channel); the larger of it and the block's value; a note-on and a note-off clear it;
 *   kind 1, "bend" (-1..1): the channel's pitch bend, added to the block's value;
 *   kind 2, "slide" (0..1): the channel's CC 74, in place of the block's value once heard.
 * A voice remembers the channel its note came on: with MPE, every note has its own; channel 0 reaches them all. The
 * bend and the slide of a channel are kept: a note struck on it later starts with them. */
void expression(uint8_t slot, uint8_t group, uint8_t channel, uint8_t note, uint8_t kind, float value);
/* One MIDI message as it is (Module.h, midiPacked) for the modules of `group` that hear them all; channel 0: none
 * (the clock). hearsMidi: does one run in that slot. */
void message(uint8_t slot, uint8_t group, uint8_t channel, uint8_t status, uint8_t a, uint8_t b);
bool hearsMidi(uint8_t slot);
/* The slot's instrument `i` (0..PER_SLOT-1): its block, 0 if none. */
uint32_t bloc(uint8_t slot, uint8_t i);
/* Its voices rendered and ADDED into l/r, glided from gain × e0 by de a sample (its block's
 * envelope, AudioEngine::blockRamp). False: nothing sounds. `peak` gets its peak (a meter). */
bool render(uint8_t slot, uint8_t i, float* l, float* r, size_t frames, float e0, float de, float& peak,
            float panL = 1.0f, float panR = 1.0f);   // its block's pan (§391)
/* The slot is emptied: its voices go silent, the next cue starts from silence. */
void clear(uint8_t slot);
/* The background work of its modules (§387): every DSP built of a module with an idle(), run by
 * Effects' task of core 0 — never the audio task. */
void background();
/* THE GUARD (AudioEngine, MESURES §383): core 1 over budget — the instrument whose sounding voices
 * cost the most loses one: faded out over one block, and the block keeps one voice fewer until the
 * next cue (a new note steals rather than takes it back). Its last voice too: an instrument that does
 * not fit alone is silenced until the next cue (§384) — never the card deaf.
 * False: nothing to cut (the effects are next). */
bool shed();

/* THE DATA OF AN INSTRUMENT (§448, InstData.h). dataReady: the sd-card task read a file — the posted entries that
 * name it are given it. dataInUse: does a posted (or running) entry hold it? — never freed while one does. Both
 * from a writer's task, never the audio's. renderedData: the data of the instrument the audio task is rendering,
 * for its module (the import nidmi_inst_data) — the audio task only, during its compute. */
void dataReady();
bool dataInUse(const uint8_t* data);
const uint8_t* renderedData(uint32_t* bytes);

/* Free the DSPs of `kind` (a place of the registry, + 1) — before an external (§397) is
 * replaced or removed. False, nothing freed, while a cue of either slot still holds that kind. */
bool releaseKind(uint8_t kind);

}  // namespace Instruments
