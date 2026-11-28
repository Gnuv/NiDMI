/*
 * DinMidi.h — the AMYboard's TRS MIDI: one input, one output, 31 250 baud (MESURES §348).
 *
 * IN (GPIO 21, through the board's optocoupler): a UART, read by its own task as soon as
 * bytes arrive, parsed (running status, real-time bytes between two data bytes, SysEx
 * skipped), and handed to the USB MIDI input's queue as a USB-MIDI packet of CABLE 1 —
 * so it takes exactly the path of a USB note: MidiTask, the scripts, the sound, the
 * transport notes. The USB keeps 64 places of that queue for itself; when the TRS finds
 * no place, it WAITS (the UART keeps the bytes), it never drops one.
 *
 * OUT: what MidiRouter sends to the USB goes to the TRS too, through a queue in PSRAM
 * and a task that writes it at the line's pace (~1 000 short messages a second at most).
 * A sender that finds the queue full waits up to 20 ms; past that the message is
 * COUNTED as lost (`/api/midi/trs` → `tx_lost`), never silently.
 * The output leg is the TRS standard: Type A (GPIO 14, the default, as shorepine's) or
 * Type B (GPIO 15); the other leg is held high. NVS `nidmi` / `midi_trs`, 'A' or 'B',
 * written at the silence; it travels with the interface.
 *
 * Only on the AMYboard: elsewhere every call does nothing.
 */
#pragma once
#include <Arduino.h>
#include <stdint.h>

namespace DinMidi {

/** Once, at boot, after the USB MIDI input queue exists. */
void begin();
bool present();

/** One message, 1 to 3 bytes (status first). From any task; never blocks more than 20 ms. */
void send(uint8_t status, uint8_t d1 = 0, uint8_t d2 = 0);

/** 'A' or 'B'. setType moves the output leg at once and keeps it (at the silence). */
char type();
bool setType(char t);

/** {"present":…,"type":"A","rx":…,"tx":…,"tx_lost":…,"rx_errors":…,"rx_waits":…} */
String json();

}  // namespace DinMidi
