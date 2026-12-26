#pragma once
/* THE CONSTELLATIONS OF A CUE (ConstellationCore.h is the kernel): the instruments of a rack on a plane, each with its aura.
 * A note lands somewhere on it, is played by those whose auras it is in, each as loud as it is near, and followed while it
 * sounds. Its key on the cue line, `constellation=<text>,…`, a snapshot field's text by rack: its block is the rack's head,
 * and an aura's `module` m the block m * RACK_STRIDE + head.
 *
 * NOBODY IS SENT ANYTHING: the instrument modules, the kits and the play-sf keyboard each ask, when a note reaches them
 * past their own tests (their group, their channel), whether they play it (part), then how loud it is now. The audio task
 * alone asks; the writers post. Followed one note in STEP each block, and only while something moves. */
#include <Arduino.h>
#include "SnapshotFields.h"

namespace Constellations {

constexpr uint8_t  RACKS = 4;                 // a cue's; beyond, a rack plays as layers, and it is said
constexpr uint8_t  NOTES = 32;                // a rack's, followed; an older one keeps the gain it has
constexpr uint32_t RACK_STRIDE = 1000000;     // RACK_ID_STRIDE of the app

// ── the writers (Instruments::configureFromCue, off: with the slot's instruments) ──
bool configureFromCue(uint8_t slot, const String& params, String& reason);
void off(uint8_t slot);
/* The place, led by a CC or an automation: constellation_x (0..1.6), constellation_y (0..1). */
bool isParam(const char* name);
bool setParam(const char* name, float value, uint8_t mask, uint8_t group, uint32_t bloc);

// ── the audio task ──
/* What a block has of a note. `tag` 0: it is in no constellation, and plays as it does. */
struct Part {
  bool     plays = true, linked = false;      // linked: its snapshot field's place is `hand`
  uint8_t  rack = 0, aura = 0;
  uint32_t tag = 0;
  float    gain = 1.0f;
  SnapshotField::Pt hand;
};
/* A note comes for the slots of `mask`, before anyone is given it (velocity 0: released). */
void event(uint8_t mask, uint8_t channel, uint8_t note, uint8_t velocity);
/* A block about to play it: is it among those chosen? The first of its rack that asks makes the note land. */
Part part(uint8_t slot, uint32_t bloc);
/* One that sounds: its gain and its place now. False: no longer followed, it keeps them. */
bool now(uint8_t slot, Part& p);
/* Once a block; moved(block, tag, gain) for those that do not ask: the kits, the play-sf voices. */
using Moved = void (*)(uint8_t slot, uint32_t bloc, uint32_t tag, float gain);
void beginBlock(uint8_t slot, size_t frames, float rate, Moved moved);

// ── loopTask ──
/* Where its notes are, for the pages: `voice` a number of the note, 255 the place. */
uint8_t spots(uint8_t slot, SnapshotFields::Spot* out, uint8_t max);
String status(uint8_t slot);

}  // namespace Constellations
