#pragma once
/* WHAT A MODULE LOADED APART MAY CALL IN THE FIRMWARE (MESURES §396): its imports, BY NAME. An
 * image (scripts/modules/extmod/build.sh) names what it calls — expf, memcpy, operator new — and
 * the card binds each name to its own address when it loads it: an image is no longer tied to
 * the firmware it was built against, only to this list and its ABI.
 *
 * The list is the contract: a name is added, never removed or changed (an image that calls it
 * would no longer load). Its ABI says what the calls mean: the Xtensa windowed ABI, float in
 * registers (-mlongcalls, the ESP32-S3's FPU) and the Module contract (Module.h); a change to
 * either is a new ABI, and the card refuses an image of another one. build.sh reads the names
 * here: a module that calls what is not listed is refused when it is built, not on the card. */
#include <stdint.h>

namespace Modules {
namespace Imports {

constexpr uint16_t ABI = 1;

struct Import {
  const char* name;
  const void* address;
};

/* The address of `name`, or null if the firmware does not offer it. */
const void* find(const char* name);
/* How many it offers (GET /api/diag/extmod says them). */
uint16_t count();
const Import& at(uint16_t i);

}  // namespace Imports
}  // namespace Modules
