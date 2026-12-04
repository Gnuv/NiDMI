#pragma once
/* THE TEST LANE (MESURES §412): a test signal asked from a distance, outside the cues — "is this speaker on,
 * which card is it?" — by the web apps only (the card's, the Dispositif's), over HTTP. One module of the
 * registry at a time (the app offers its GENERATORS: test, talk), its settings by name, for `seconds` (30
 * by default, 600 at most): then it stops by itself. Nothing native in OSC: a learnt OSC address will
 * reach it later, like a learnt CC, never a built-in address.
 *
 * Like the listening path (§252): mixed after the STOP's gate — a cue, a GO, a STOP do not touch it; its
 * own stop does — and NOT through the output volume: its level is the module's (dBFS at the DAC). A
 * 5 ms fade in and out. Off, it costs the audio task one atomic load a block.
 *
 * Preparation, not playing: refused under the live lock (not a GESTE, §197 — 423), and stopped by the loop
 * as soon as the card is locked. Only the firmware's own modules: an external can be removed while it plays.
 * Its state in PSRAM, allocated the first time a module needs it, and kept.
 *
 * Announced: NIDMI_TEST:<status>, on each start, stop and end (the loop, poll()). */
#include <Arduino.h>

namespace TestLane {

constexpr float DEFAULT_SECONDS = 30.0f;
constexpr float MAX_SECONDS = 600.0f;

// ── The web server ───────────────────────────────────────────────────────────
/* Start (or retune, the same module playing: its settings change, it is not restarted) module `id`:
 * `values` its settings in module.json order — NAN keeps the module's default; for `seconds`. */
bool start(const char* id, const float* values, uint8_t count, float seconds, String& reason);
void stop();
/* {"active":…,"module":"…","remaining_s":…} — what plays and how long it has left. */
String status();

// ── The loop ─────────────────────────────────────────────────────────────────
/* Each turn: stops the lane when the card is locked, announces what changed. */
void poll();

// ── Audio task ───────────────────────────────────────────────────────────────
/* After the gate: the lane added to the block (interleaved, saturated). `sr`: the card's real rate. */
void mix(int16_t* interleaved, size_t frames, uint32_t sr);

}  // namespace TestLane
