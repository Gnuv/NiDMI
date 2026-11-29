#pragma once
// src/diag/HealthLog.h — THE CARD'S HEALTH, KEPT IN TIME (MESURES §362, PROPOSITION_SANTE.md).
//
// Régler → Santé draws the cores' load, the audio margin, the late blocks, the MIDI's worst
// turn, the memory, over 1 min to 24 h. The CARD keeps that history (the headless rule: it is
// the one that knows, and a page reloaded, or opened on a second device, must see the past):
// three rings in PSRAM — a sample a second over 10 min, one per 10 s over 1 h, one per minute
// over 24 h (~48 KB, nothing in internal RAM, nothing in flash: lost at a restart).
//
// What it costs: nothing is MEASURED anew on the audio's or the MIDI's path. It reads counters
// the card already keeps (the idle tasks' run-time counters, every 100 ms for the peaks; the
// worst audio block and MIDI turn of the second, kept beside the ones the diagnostics read and
// reset; the late blocks; the heap), once a second, from the loop. Its own worst tick is kept
// and said (`tick_worst_us`), so the cost is read, not assumed.
//
// Locked (§363): nothing kept, nothing pushed, the history refused — unless Live::rehearsal(), which
// keeps a light history (no heap walk, nothing pushed), read after unlocking. Unlocked, the largest
// heap block is walked each second only for a tab that watches, every 10 s otherwise.
//
// Never polled: NIDMI_HEALTH:<sample> once a second to the tabs that asked (HEALTH:1), and the
// past once, when the page asks (GET /api/health/history?range=1m|10m|1h|boot).
#include <Arduino.h>

namespace HealthLog {

/** One sample: a second, or the merge of 10 s or a minute. 20 bytes, sent AS IS (little-endian, base64) by
 *  /api/health/history — health-view.js reads this layout: change both together. */
struct Sample {
  uint8_t  c0, c1;        // each core's mean load, %
  uint8_t  c0p, c1p;      // each core's worst 100 ms, %
  uint8_t  audio;         // the worst audio block's round trip, % of the late threshold (100 = late)
  uint8_t  render;        // the worst block's rendering, % of a block's duration
  uint8_t  late;          // audio blocks late (flash writes apart)
  uint8_t  flashLate;     // ... and those during a flash write, apart (nothing heard)
  uint16_t midiUs;        // the MIDI task's worst turn, µs away from its 10 ms
  uint8_t  midiLate;      // its turns more than 5 ms away
  uint8_t  flags;         // 1: a flash stop over 5 ms; 2: a sample the loop was late for
  uint16_t heapLargest;   // the largest internal block, bytes (the number that decides); 0xFFFF: not measured
  uint16_t psramKb;       // PSRAM free, KB
  uint16_t health;        // the light's word (nidmi_sante: sd, dropouts, load…)
  uint16_t reserved;
};

/** From the loop, every turn: reads, and once a second keeps and announces. */
void tick();

/** The past, as JSON, built in PSRAM. `range`: "1m", "10m", "1h", "boot". */
bool json(const String& range, char*& text, size_t& len);

}  // namespace HealthLog

/** The MIDI task's turn, µs away from its period: kept, worst of the second. MidiTask only. */
extern volatile uint32_t g_healthMidiWorstUs;
