/* ModuleMidi.h — THE MIDI A MODULE SENDS (nidmi_midi_out, Imports.cpp): a Pure Data patch's [noteout], [ctlout], [midiout]…
 *
 * The audio task leaves each message in a ring of its own (PSRAM); the loop, every millisecond, hands them to the card's
 * MIDI outputs (MidiRouter::sendOutside) — never to its own instruments. Full, the last places are for the note-offs: a
 * note that did not leave is a missing note, a note-off that did not is a hung one. */
#pragma once
#include <stdint.h>

namespace ModuleMidi {
void begin();                 // the ring; once, before any module plays
void flush();                 // the loop only
uint32_t sent();              // since the boot
uint32_t lost();              // the ring was full
}  // namespace ModuleMidi
