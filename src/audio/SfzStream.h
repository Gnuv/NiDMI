#pragma once
// src/audio/SfzStream.h — A KIT TOO BIG FOR THE PSRAM, READ FROM THE SD AS IT PLAYS (MESURES 500).
//
// The START of each of its sounds is in PSRAM (SfzStore loads it): a note starts from there, with no delay. The rest
// comes through a ring per sounding voice, filled by ONE task (core 0) that always serves the voice about to run dry
// first. The audio never waits: it reads what has come, and a voice short of data leaves in a 5 ms fade (sfz16.h).
//
// HOW MANY VOICES the card can bring is not a figure written here: it is the bandwidth measured on this card (each
// read is timed), less a margin, against what the voices ask (their channels, their pitch). When a new note does not
// fit, the QUIETEST voice being read leaves in a fade: the attack always plays.
//
// A LOOPED sound (MESURES 501): the reader lays the laps of the loop one after the other in the ring; a loop shorter than
// the ring is read once, and costs the card nothing more. The key released, the voice goes on past the loop's end at
// once: the first moments of what follows are in PSRAM too (`tail`), the time to fetch the rest.
//
// WHO TOUCHES WHAT:
//   - the audio task: which voice has which ring, where it is (`consumer`), the requests;
//   - the reader: `lo`, `hi`, the rings' contents;
//   - the sd-card task: the Sources (opened with a kit, closed with it), the rings' memory.
//   A Source is only used by the reader under the lock, and closed under it. The audio never takes it.
#include "SdClusters.h"
#include <Arduino.h>
#include "sfz16.h"

namespace SfzStream {

constexpr uint32_t RING_BYTES = 32768;        // one voice: 0.37 s in mono, 0.19 in stereo at 44.1 kHz
constexpr uint8_t  RINGS      = 16;
constexpr uint32_t RINGS_BYTES = RINGS * (RING_BYTES + 4);

struct Source;                                // where a sound is on the card: its clusters

// ── The sd-card task ─────────────────────────────────────────────────────────
/* `path` on the card and its cluster map, its PCM from byte `dataOffset`; read in `channels` (1 for a stereo file:
 * folded). It takes the map. Null: no PSRAM, the map is still the caller's. */
Source* open(SdClusters::Map* map, const char* path, uint32_t dataOffset, uint32_t frames, uint8_t fileChannels, uint8_t channels);
void    tail(Source* s, const void* data, uint32_t from, uint32_t frames);   // what follows its loop, kept in memory with its start
void    close(Source* s);                     // no voice plays it any more
bool    prepare();                            // the rings and the reader; false: no PSRAM
void    rest();                               // the last Source is closed: the rings are given back
void    remounted();                          // the card is back: where every sound is, again
void    timed(uint32_t bytes, uint32_t us);   // a read of the card made elsewhere, for its bandwidth
void    giveWay();                            // before a long read of the card: waits while a voice is short (50 ms at most)

// ── The audio task ───────────────────────────────────────────────────────────
void sweep();                                 // each block: the rings of the voices that ended
void manage(uint8_t engine, sfz16_engine* eng);   // before an engine renders: rings for its new voices
void fetch(void* engine, int voice, const sfz16_sample* s, uint32_t frame, sfz16_window* w);   // sfz16_fetch

// ── Any task ─────────────────────────────────────────────────────────────────
bool     anyActive();                         // a voice is being read
uint32_t ringsBytes();                        // PSRAM held now
String   diagnostics();                       // JSON object

}  // namespace SfzStream
