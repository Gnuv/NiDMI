#pragma once
/* THE LIVE CHAIN THAT WAITS FOR ITS EXTERNALS (MESURES §467).
 *
 * The live routes (POST /api/audio/fx, /api/audio/inst) send the cue that plays its effects or its instruments,
 * whole. An external no cue named yet — an effect just put on the cue that plays, its line not yet sent — is not
 * loaded: the route refused the chain, and the cue kept playing without it. Now the chain WAITS, as a jump does
 * (§431): its externals are wanted (External::wantLive) and loaded by the storage task; the cue goes on with the
 * chain it had; once they are there — or after WAIT_MAX_MS, whatever loaded — the loop applies it to the slot
 * that plays. A newer chain of the same kind replaces the one that waits; a cue change drops it (the new cue
 * brings its own line). */
#include <Arduino.h>

namespace LiveChain {

constexpr uint8_t  FX = 0, INST = 1;
constexpr uint32_t WAIT_MAX_MS = 3000;

enum Result : uint8_t { APPLIED, REFUSED, PENDING };

/* From the web server: apply `keys` (the cue's keys: fx=…;fxmix=… or inst=…;instdata=…) to the slot that plays
 * now, or leave it waiting for its externals. REFUSED: `reason` says why. */
Result submit(uint8_t kind, const String& keys, String& reason);

/* From the loop, each turn: a chain that waited, applied once its externals are there. */
void tick(uint32_t nowMs);

}  // namespace LiveChain
