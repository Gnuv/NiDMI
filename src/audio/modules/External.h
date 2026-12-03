#pragma once
/* A MODULE LOADED APART FROM THE FIRMWARE (spike, MESURES §395) — Max's and Pure Data's
 * externals: an instrument module built alone (scripts/modules/extmod/build.sh), sent to the
 * card, copied into PSRAM and run from there through the instruction bus (the ESP32-S3's MMU
 * shows the same PSRAM page at 0x3C… for data and 0x42… for code).
 *
 * What the spike answers: what such a module costs in cycles against the same module compiled
 * in, what it takes of PSRAM, how long it takes to load. It stands IN PLACE of the built-in module
 * of the same id while switched on (`use`): the cue, the voices, the costs are the built-in's.
 * Its imports (libm, memcpy, new/delete) are bound to the addresses of the firmware it was built
 * against: an image runs on that build only. */
#include <Arduino.h>
#include "Module.h"

namespace Modules {
namespace External {

/* Load an image (`len` bytes), replacing the previous one (switched off first). A writer: the
 * web server. False, with the reason, if the image is not one, or names no built-in instrument,
 * or the PSRAM is short. */
bool load(const uint8_t* image, size_t len, const char* id, String& reason);
/* Play the loaded module in place of the built-in one (true), or the built-in again. */
bool use(bool on, String& reason);
/* What the instruments ask for kind `index` (Modules::INST): the loaded module standing in, or
 * null. Read by the audio task: one load of a pointer. */
const Module* instead(uint8_t index);
/* Run the built-in and the loaded compute() side by side on voices of their own, `rounds`
 * blocks of 128 frames each, outside the audio task: the cycles of each (JSON). */
String compare(uint16_t rounds);
/* The image, its addresses, what it took: JSON. */
String status();

}  // namespace External
}  // namespace Modules
