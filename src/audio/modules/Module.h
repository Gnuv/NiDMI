#pragma once
/* THE MODULE CONTRACT (MESURES §284, CONSTRUCTEUR_FIRMWARE.md in the app repository).
 *
 * A module is a FOLDER, src/audio/modules/<id>/: its module.json (what it is: its parameters,
 * its CC prefix, its faceplate, its provenance), its source (a Faust .dsp) and the C++ drawn
 * from it. Nothing in the firmware names a module: the build GENERATES the registry
 * (scripts/modules/generate-registry.py -> Modules.gen.h / Modules.gen.cpp) from the folders a
 * recipe keeps — a module left out is not even compiled. The card declares what it carries
 * (GET /api/audio/modules) and the app draws its menus, faceplates and cue keys from it.
 *
 * Two ROLES (§378). An EFFECT (fx), stereo in, stereo out. An INSTRUMENT (inst): ONE VOICE, no
 * input, one or two outputs — the card plays `voices` of them (Instruments.h), each a note: the
 * voice's freq (Hz), gate (0/1) and gain (velocity, 0..1) are set by note(), never by the cue.
 * What the audio path sees of a module:
 *   create(mem, rate, self)  build it in `bytes` of PSRAM the card gives (a writer, never the
 *                            audio task); returns the handle, or null;
 *   compute(h, n, in, out)   n frames (at most 128), in[0..1] -> out[0..1], never in place;
 *                            no allocation, no lock, no I/O;
 *   clear(h)                 forget its state: the next block starts from silence;
 *   set(h, i, v)             parameter i (module.json order), already within its bounds;
 *   note(h, freq, gate, gain) an instrument's voice: the note it plays (null for an effect);
 *   read(h, i)               what the module SAYS (§380): its output i to the scripts' bus,
 *                            after compute — a follower's envelope. Read by the audio task, the
 *                            loop publishes it as r("<id>.<output>") (Effects::publishBus);
 *   idle(h)                  its BACKGROUND work (§387, module.json "background": true; null if
 *                            none): what a Eurorack module does in its main loop while the
 *                            interrupt renders — Clouds' FFTs —, or a clear() too heavy for the
 *                            audio task (Elements' 180 KB). Called by a task of core 0 (Effects,
 *                            priority 1) every millisecond, for every DSP built of the module,
 *                            CONCURRENTLY with compute() and clear(): the module guards what may
 *                            not overlap, and returns at once when it has nothing to do.
 * A Faust class gets all four from FaustModule<T> (FaustModule.h): a Faust module has no C++
 * written by hand. */
#include <stdint.h>
class String;   // Arduino's (json()); a module image, built without Arduino, needs no more
#ifdef NIDMI_EXTERNAL_IMAGE
extern "C" const char* nidmi_card_text(int what);   // an import (Imports.cpp), see cardText below
#endif

namespace Modules {

struct Param {
  const char* id;       // "cutoff": the app's parameter, and after the prefix the card's name
  const char* name;     // "lp_cutoff": what a learnt CC, an automation, setParam name it
  const char* zone;     // the Faust slider's label ("cutoff"), null for a hand-written module
  float def, lo, hi;
  bool  octaves;        // a CC spreads it by octaves (module.json "scale": "log")
};

struct Module;
typedef void* (*CreateFn)(void* mem, int sampleRate, const Module& self);
typedef void  (*ComputeFn)(void* h, int frames, float** in, float** out);
typedef void  (*ClearFn)(void* h);
typedef void  (*SetFn)(void* h, uint8_t i, float v);
typedef void  (*NoteFn)(void* h, float freq, float gate, float gain);
typedef float (*ReadFn)(void* h, uint8_t i);
typedef void  (*IdleFn)(void* h);

/* One output to the scripts' bus (§380): module.json "bus", a Faust bargraph. */
struct BusOut {
  const char* id;       // "env"
  const char* name;     // "follower.env": what r() reads
  const char* zone;     // the bargraph's label
};
constexpr uint8_t BUS_MAX = 4;

enum Role : uint8_t { FX_ROLE = 0, INST_ROLE = 1 };

struct Module {
  const char*  id;      // "low-pass", in dashes: the cue's key and the app's procFile
  const char*  prefix;  // "lp"
  const Param* params;
  uint8_t      paramCount;
  uint32_t     bytes;   // what create() needs, in PSRAM
  CreateFn     create;
  ComputeFn    compute;
  ClearFn      clear;
  SetFn        set;
  Role         role;
  uint8_t      outputs;       // an instrument's voice: 1 (mono, both sides) or 2
  uint8_t      voicesDef;     // an instrument: the voices a block gets by default, and at most
  uint8_t      voicesMax;
  NoteFn       note;          // an instrument's voice; null for an effect
  const BusOut* bus;          // its outputs to the scripts' bus (§380), null if none
  uint8_t      busCount;
  ReadFn       read;
  IdleFn       idle;          // its background work on core 0 (§387), null if none
};

/* MIDI AS IT IS, IN AND OUT — a Pure Data patch with [midiin], [ctlin], [noteout]… (scripts/modules/heavy). Nothing of the
 * contract changes: IN, a parameter whose id is "midi" (module.json "midi": true, the rack does not show it) is given every
 * message its block hears, one set() each, in order, between two blocks — status, two data, packed in a whole number a
 * float holds exactly; 0 is no message. An instrument that has one is played as ONE instance (voices.max 1), always
 * running, and note() never comes. OUT, the import nidmi_midi_out (Imports.cpp), from compute() and clear(): the message
 * leaves by the card's MIDI outputs — not to its own instruments, which would play it back to the module. What a module
 * turned on outside it turns off in its clear(). */
constexpr const char* MIDI_PARAM = "midi";
inline float midiPacked(uint8_t status, uint8_t a, uint8_t b) { return (float)(((uint32_t)status << 16) | ((uint32_t)a << 8) | b); }

/* What the card can SAY of itself (talk, MESURES §410): a text by choice, or null. Set by the firmware
 * (src/audio/CardText.cpp, published by the loop: what it returns stays valid while the module reads it);
 * null in the bench and the browser. An external asks the firmware's by the import nidmi_card_text (§515):
 * these four texts, to be read, and nothing else of the card. */
enum CardText : int { CARD_IP = 1, CARD_MAC = 2, CARD_CHIP = 3, CARD_COMPOSITION = 4 };
#ifdef NIDMI_EXTERNAL_IMAGE
inline const char* (*cardText)(int what) = nidmi_card_text;
#else
inline const char* (*cardText)(int what) = nullptr;
#endif

}  // namespace Modules

#include "Modules.gen.h"

namespace Modules {

/* The effects this firmware carries, in the registry's order (generated). */
extern const Module* const FX[FX_COUNT > 0 ? FX_COUNT : 1];
/* The instruments (§378), likewise. */
extern const Module* const INST[INST_COUNT > 0 ? INST_COUNT : 1];

/* EXTERNALS (MESURES §397, External.h): EXTERNALS_MAX places after the registry's, for
 * modules the firmware does not carry. A KIND is a place: 0..FX_COUNT-1 the registry's effects,
 * then the loaded ones; the same for the instruments. What plays at a place is asked of
 * fxAt / instAt — never of FX[] / INST[], which know neither a loaded module nor one that
 * stands in for a built-in. Null: an empty place. */
/* Sixteen places (§431): what a composition names may be far more — the card loads those of the cue
 * that plays and of the ARMED cue, and unloads the least recently used when it needs a place. */
constexpr uint8_t EXTERNALS_MAX = 16;
constexpr uint8_t FX_KINDS = FX_COUNT + EXTERNALS_MAX;
constexpr uint8_t INST_KINDS = INST_COUNT + EXTERNALS_MAX;
const Module* fxAt(uint8_t kind);
const Module* instAt(uint8_t kind);

/* The module of that id, or null — and its index. */
const Module* find(const char* id, uint8_t* index = nullptr);
/* The module and parameter whose card name (prefix_id, "lp_cutoff") is `name`; false if none. */
bool findParam(const char* name, uint8_t& module, uint8_t& param);
/* The same, among the instruments (§378). */
const Module* findInst(const char* id, uint8_t* index = nullptr);
bool findInstParam(const char* name, uint8_t& module, uint8_t& param);
/* What the card declares (GET /api/audio/modules): every module's module.json — the generated
 * ones, then the externals ("external": true). */
String json();
/* The signature of that text (an ETag, quotes included): what it is made of, read, not composed. */
String signature();
/* The ids, comma-separated ("low-pass,ambience"): what a refusal says a cue may hold. */
const char* ids();
const char* instIds();
/* A REFUSED ENTRY OF A CUE, SAID (§467). `noteUnknown`: the id of `item` ("<id>:<block>:…") added to `buf`,
 * comma-separated, while it fits. `refusedSaid`: the reason, in the user's words — the ids neither the
 * firmware carries nor an external loaded (one the card stores loads when a cue names it), and how many
 * went past the `perCue` a cue holds. `what`: « effet », « instrument ». */
void noteUnknown(const String& item, char* buf, uint32_t size);
String refusedSaid(const char* what, const char* unknown, uint8_t over, uint8_t perCue);

}  // namespace Modules
