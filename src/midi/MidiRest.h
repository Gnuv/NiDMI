#pragma once
#include <stdint.h>

/* THE MIDI TASK LEAVES SOME OF CORE 0 TO THE OTHERS, HOWEVER MUCH COMES IN.
 *
 * MidiTask (19) runs above everything on core 0 but the sensors. While messages come faster than the scripts take
 * them, one is always waiting: it never slept, nothing below ran — the network, the SD readers —, and after 5 s without
 * IDLE0 the task watchdog restarted the board. A board with too much to do must slow down, not restart.
 *
 * Nothing is dropped here: a message waits longer. Behind a full queue the USB makes the computer wait
 * (UsbMidiManager, « RIEN NE SE PERD »). The audio is on the other core and sees nothing of it.
 *
 * What is measured is what the watchdog looks at: how long ago IDLE0 last ran. While it runs — any normal play — this
 * costs two reads of the clock per message and never sleeps. The longer it has been kept out, the longer the task
 * rests: the readers below may need a good share of the core before IDLE0 gets any. */
namespace MidiRest {

void begin();      // once, before MidiTask starts
/* MidiTask only, holding no lock: after a message, after a step of its turn. */
void giveWay();

struct Stats { uint32_t rests, restedMs, idleGapMaxMs; };   // since the last reset (/api/diag/gigue)
void stats(Stats& s);
void reset();

}  // namespace MidiRest
