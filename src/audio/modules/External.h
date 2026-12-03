#pragma once
/* MODULES LOADED APART FROM THE FIRMWARE (MESURES §395-397) — Max's and Pure Data's externals: a
 * module built alone (scripts/modules/extmod/build.sh), sent to the card, copied into PSRAM and run
 * from there through the instruction bus (the ESP32-S3's MMU shows the same PSRAM page at 0x3C…
 * for data and 0x42… for code). What it calls in the firmware is bound BY NAME when it loads
 * (Imports.h); what it IS — id, parameters, voices, bus, its module.json — travels in the image.
 *
 * Two uses. A module the firmware does not carry takes one of the LOADED_MAX places after the
 * registry's (Module.h: fxAt / instAt): cues, parameters, learnt CCs, costs and
 * GET /api/audio/modules see it as any other ("loaded": true). A module of the same id as a
 * built-in one STANDS IN for it while switched on (`use`), the built-in's descriptor kept — what
 * the bench compares (§395-396). At most LOADED_MAX images of either kind. Gone at a restart:
 * nothing is stored yet. */
#include <Arduino.h>
#include "Module.h"

namespace Modules {
namespace External {

/* Load an image (`len` bytes); `id` says which module it was. Replaces the image loaded for the
 * same id: a stand-in switched off first; a module of its own once no cue holds it (its voices
 * and DSPs are freed). A writer: the web server. False, with the reason, if the image is not one,
 * is of another ABI, calls what this firmware does not offer, is not a valid module (or names
 * parameters another module has), no place is free, a cue holds the one it replaces, or the
 * PSRAM is short. */
bool load(const uint8_t* image, size_t len, String& id, String& reason);
/* Remove the module loaded apart as `id` (a stand-in switched off, a module of its own no cue
 * holds), its PSRAM given back. */
bool remove(const char* id, String& reason);
/* Play the stand-in for `id` in place of the built-in one (true), or the built-in again. */
bool use(const char* id, bool on, String& reason);
/* A stand-in, for a built-in's kind (Modules::INST / Modules::FX index); null if none. Read by the
 * audio task (through instAt / fxAt): one load of a pointer. */
const Module* insteadInst(uint8_t index);
const Module* insteadFx(uint8_t index);
/* The module of its own at loaded place `place` (0..LOADED_MAX-1) of that role, or null. */
const Module* loadedAt(Role role, uint8_t place);
/* The module.json of the modules of their own of that role, comma-separated, "loaded": true. */
String declared(Role role);
/* Run the built-in and the stand-in for `id` side by side, `rounds` blocks of 128 frames each,
 * outside the audio task: the cycles of each, and how far their outputs differ (JSON). */
String compare(const char* id, uint16_t rounds);
/* What is loaded, and what the firmware offers to import: JSON. */
String status();

}  // namespace External
}  // namespace Modules
