#pragma once
/* MODULES LOADED APART FROM THE FIRMWARE (MESURES §395-396) — Max's and Pure Data's externals: a
 * module built alone (scripts/modules/extmod/build.sh), sent to the card, copied into PSRAM and
 * run from there through the instruction bus (the ESP32-S3's MMU shows the same PSRAM page at
 * 0x3C… for data and 0x42… for code). What it calls in the firmware is bound BY NAME when it loads
 * (Imports.h): an image runs on any firmware of the same ABI that offers its names.
 *
 * Still a stand-in: a loaded module takes the place of the built-in module of the same id —
 * instrument or effect — while switched on (`use`): the cue, the voices, the parameters, the
 * costs are the built-in's. At most SLOTS loaded at once, one per built-in. */
#include <Arduino.h>
#include "Module.h"

namespace Modules {
namespace External {

constexpr uint8_t SLOTS = 4;

/* Load an image (`len` bytes) for the built-in module `id`, replacing the one loaded for it
 * (switched off first). A writer: the web server. False, with the reason, if the image is not
 * one, is of another ABI, calls what this firmware does not offer, names no built-in module, or
 * the PSRAM is short. */
bool load(const uint8_t* image, size_t len, const char* id, String& reason);
/* Play the module loaded for `id` in place of the built-in one (true), or the built-in again. */
bool use(const char* id, bool on, String& reason);
/* What the instruments / effects ask for kind `index` (Modules::INST / Modules::FX): the loaded
 * module standing in, or null. Read by the audio task: one load of a pointer. */
const Module* insteadInst(uint8_t index);
const Module* insteadFx(uint8_t index);
/* Run the built-in and the loaded compute() of `id` side by side, `rounds` blocks of 128 frames
 * each, outside the audio task: the cycles of each, and how far their outputs differ (JSON). */
String compare(const char* id, uint16_t rounds);
/* What is loaded, and what the firmware offers to import: JSON. */
String status();

}  // namespace External
}  // namespace Modules
