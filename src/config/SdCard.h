#pragma once
// src/config/SdCard.h — THE SD CARD, declared as a component (`sd_spi`).
//
// A file SUPPORT next to `storage` (Stockage.h): the same layout (`/samples` for
// sounds), another volume — `sd` — that /api/fichiers reports with its state.
// What the firmware does with it, for now:
//
//   - it MOUNTS it when the component is declared (at boot, or as soon as the
//     user declares it);
//   - it reads its sounds — `/samples/*.wav`, 16-bit PCM — into PSRAM like those
//     of storage: same store (SampleStore), same names in the cues. A name that
//     storage already holds wins. Sounds too long for PSRAM are STREAMED instead
//     (SdStream.h);
//   - it WRITES three things: the SFZ kits the editor saves — a `.sfz` or a `.wav` under /sfz
//     (requestWrite, MESURES §248) —, the externals' reserve, `/externals/*.external` (§427), and
//     a sound sent to /samples, written in pieces (beginSoundWrite, §432). No delete, no composition or .instrument on the card
//     (CONVERGENCE §9.7, later); the rest is filled from a computer.
//
// ITS OWN TASK, never the loop nor the web server. Mounting a card means SPI
// exchanges that can take a while (an absent card makes you wait); reading a
// multi-MB sound takes seconds. Neither the loop (cues, RTP-MIDI, OSC), nor
// async_tcp (5 s watchdog), nor the audio may wait for it: the task has priority
// 1, runs on core 0, is born and dies on demand (no stack kept in internal RAM)
// and yields the CPU after every chunk it reads.
//
// Removing the component unmounts the card but does NOT unload the sounds
// already read: they stay playable until the next boot (SampleStore only gives
// PSRAM back one sound at a time, when a storage file is deleted — it has no
// "unload a volume").
#include "../audio/Peaks.h"
#include <Arduino.h>
#include <FS.h>

namespace SdCard {

constexpr const char* VOLUME_ID = "sd";          // the id /api/fichiers gives it
constexpr const char* FOLDER    = "/samples";    // same layout as storage
/* 40 MHz: scattered reads of 16 KB at 2 602 KB/s with the overlapped driver (SdSpiDisk.cpp), against 1 574
 * at 20 MHz — four long stereo sounds at once need 705, a big kit streamed from the SD all the rest. A loose
 * wire does not always hold it: the driver then HALVES the clock by itself (40, 20, 10, 5 — SdSpiDisk.h,
 * `frequency`) and says so (/api/diag/sd `hz`, `hz_fallbacks`). `measure(..., hz)` remounts the card at
 * another frequency to try it. */
constexpr uint32_t    DEFAULT_FREQUENCY_HZ = 40000000;
/* Below this the bus is SAID slow (`sd_ralentie`): four streams at once no longer hold (§205). At 20 MHz, after
 * one fallback, they do. */
constexpr uint32_t    SLOW_HZ = 20000000;

// The component is declared: its pins are known, the card is to be mounted.
// Idempotent (boot-time restoration, then an identical re-declaration).
void declare(uint8_t cs, uint8_t sck, uint8_t miso, uint8_t mosi);
// The component is removed: the card gets unmounted.
void undeclare();

bool     declared();
bool     mounted();         // the card answered and its file system is mounted
uint64_t capacityBytes();   // its capacity in bytes, 0 when not mounted

/* A user GESTURE may have changed things (they just plugged the card in): a new
 * attempt, at most one every 5 s, in the task. Called by the file list when the
 * component is declared but the card is absent. */
void retryIfDue();

/* THE CARD'S SUPERVISION — from the loop, cheap (it throttles itself to 250 ms): remounts a
 * card that is missing or was lost, declares lost a card whose reads fail in a row, reads
 * failed heads again, and ANNOUNCES each change of state (`NIDMI_SD:<state>`). Headless: no
 * app, no page needed. */
void service();
uint32_t attempts();        // mounting attempts since boot
uint32_t lostCount();       // times the card was lost since boot (a loss is remembered by the health for a minute)
uint32_t frequency();       // the clock the bus runs at now (0: not mounted)
/* "off" (not declared), "ok" (mounted), "absent" (declared, never answered), "lost" (it was
 * mounted, its reads failed in a row, it has not come back). */
const char* state();

/* SampleStore has finished reading storage: the card's sounds may follow. */
void loadSounds();
/* The card's sounds are in the store, or will not come: no card declared, a card absent or lost
 * (once a mount was tried), or no load asked nor running. The cue the board plays by itself at
 * boot waits for it — its sounds of the SD were not loaded yet (MESURES §236). Any task. */
bool soundsSettled();
/* Loads and parks its sounds as the cues want them (AudioEngine::settleSdSounds), in its task. */
void settleSounds();
/* HEADS of streamed clips were requested (SdStream.h): the task reads them, one by one. */
void loadHeads();
/* The externals' reserve on the card (External.h, SD_FOLDER, MESURES §427) to be indexed again: at each
 * mount, after a file written under it, and when storage forgot one the SD holds too. Callable from ANY task. */
void rescanExternals();
/* The card is declared and its externals are not indexed yet (the first seconds after a start, a mount): nobody
 * can say whether it holds one. False with no card in the slot. Any task. */
bool externalsPending();
/* The SFZ store has a wish or housekeeping waiting (SfzStore.h): the task serves it —
 * reads the kit, retires what no cue names. Callable from ANY task; never waits. */
void requestSfz();
/* An instrument's data was asked for (InstData.h, §448): the task reads it. Callable from ANY task; never waits. */
void requestInstData();

/* THE KITS' FILES, FOR THE SFZ EDITOR (MESURES §248) — one job at a time, done by the task: the SD is
 * never read from async_tcp (a multi-sector read from there made the card stop answering).
 *   requestWrite: write a file under /sfz. `data` is a PSRAM buffer the card TAKES (freed after the
 *                 write, or now on a refusal). Then every kit in memory that reads it is read again
 *                 (SfzStore::refresh); announced `NIDMI_SD_WRITE:ok|error:<path>`.
 *   requestRead:  read a file whole into PSRAM; takeRead() hands it over once it is done (200; 409
 *                 still reading; 422 failed, `reason`; 404 another job, or already taken). A read
 *                 nobody takes is dropped after 10 s.
 * Both return at once — false with `reason` when the card is absent or another job holds the slot.
 * jobStatus(): the last job, as JSON — {"job","kind":"read"|"write","state":"pending"|"done"|"failed",
 * "path","bytes","ms","reloaded","reason"}. Any task. */
bool   requestWrite(const char* path, uint8_t* data, size_t n, uint32_t& job, String& reason);
/* Delete a file: the externals' reserve only (External::remove) — nothing else on the SD is deleted by the card. */
bool   requestRemove(const char* path, uint32_t& job, String& reason);
/* THE WAVEFORM OF A STREAMED SOUND (MESURES §253): the same slot, a third kind — the task reads
 * the sound's data (`frames` frames of `channels` from byte `dataOffset`), whole up to 2 MB, else
 * its head (up to its first sound, 1 MB at most) and one 4 KB window per column, and keeps the
 * result. takePeaks(): 200 (`r` filled), 409 still reading, 422 failed (`reason`), 404 another job. */
bool   requestPeaks(const char* path, uint32_t dataOffset, uint32_t frames, uint32_t rate,
                    uint8_t channels, uint32_t& job, String& reason);
int    takePeaks(uint32_t job, Peaks::Result& r, String& path, String& reason);
bool   requestRead(const char* path, uint32_t& job, String& reason);
int    takeRead(uint32_t job, uint8_t*& data, size_t& n, String& path, String& reason);
/* A SOUND WRITTEN TO /samples BY THE NETWORK (MESURES §432) — the same slot, a fourth kind ("sound").
 * The body is too big to hold whole (a long sound: 11.6 MB), so it is never kept: async_tcp pushes each
 * piece into a 256 KB ring in PSRAM (pushSoundWrite WAITS, 1 ms at a time, when it is full — TCP then
 * slows the sender), the task writes it to `/samples/<name>.part`, swaps it in, then declares it to the
 * sound store like a sound found at mount (a long one is played as a stream). The header is checked
 * BEFORE (FichiersAPI: 16-bit PCM, mono or stereo). Announced `NIDMI_SD_WRITE:ok|error:<path>`.
 *   beginSoundWrite: takes the slot for `total` bytes; false with `reason` (card absent, slot busy).
 *   pushSoundWrite:  async_tcp only; false (with the task's reason) once the job failed.
 *   abortSoundWrite: the client went away before the last byte — the `.part` is dropped.
 * The SD is not the flash: writing it does not stop the cache, so it does not wait for the silence;
 * it shares the bus with the streams — refused while live (the lock: POST /api/fichier is no gesture). */
bool   beginSoundWrite(const char* path, size_t total, uint32_t& job, String& reason);
bool   pushSoundWrite(uint32_t job, const uint8_t* data, size_t n, String& reason);
void   abortSoundWrite(uint32_t job);
String jobStatus();

// Opens a card file for reading; an empty File when the card is not mounted.
File open(const char* path);
/* The same, FOR THE WEB SERVER (a file list walks the directory in async_tcp, which has a 5 s
 * watchdog): an empty File as soon as a read has failed and the card has not been checked since,
 * or while it is — a card that hangs would make every directory read wait for its timeout. The
 * list then simply does not show the SD for a moment. The streams and the heads use `open`:
 * they must try again. */
File openForWeb(const char* path);
/* A folder's entries without opening them (SdSpiDisk::listDir), under the same guard. Read once, then KEPT in
 * PSRAM until the card's content changes (a mount, a file we write — nothing else writes on it): the app asks
 * for these lists at every opening, and each walk held the web server 0.4 s, the other requests behind it
 * (MESURES §511). */
bool listForWeb(const char* path, bool (*visit)(const char* name, bool dir, uint32_t size, void* ctx), void* ctx);

/* DIAGNOSTICS — a board without a serial port cannot say why a card won't mount.
 * The `[SD]` messages go to the web console (NIDMI_WEB_LOG); and when mounting
 * fails the task PROBES the bus by hand: CMD0 then CMD8 at 400 kHz. A live card
 * answers 0x01 to CMD0; 0xFF is silence (card absent, MISO, power or CS badly
 * wired). This is what /api/diag/sd returns.
 *   retry   : forces a new attempt right now (no 5 s wait).
 *   wiring  : probes the wiring (MISO at rest, MISO/MOSI swapped) when it won't mount.
 *   measure : the name of a .wav in /samples whose sequential read is timed
 *             (throughput, worst latency of a 16 KB chunk, a seek to the middle) —
 *             what sizes the streamed reading. `hz`: the bus frequency.
 * The measurement runs in the task; the request does not wait: read the
 * diagnostics again until `measure.state == "finished"`. */
String diagnostics();
void   tryMount();
// The wiring probe (MISO level, swapped MISO/MOSI) — card NOT mounted only.
void   probeWiring();
bool   measure(const char* name, uint32_t hz);
// Reads random spans of a streamed sound through its cluster map and through FatFs, and compares them
// (/api/diag/sd?verify_map=<name>) — refused while sounds of the card play.
bool   verifyMap(const char* name);
// BENCH: every cluster map becomes stale (as after a remount); rebuilt 2 s later (/api/diag/sd?simulate_stale=1).
void   simulateStale();
// BENCH: for `ms` milliseconds every read fails, as a card pulled out and put back would. An
// outage longer than the checks (~1 s) makes the card be declared lost, unmounted, then
// remounted; a shorter one is a glitch that passes. (/api/diag/sd?simulate_loss=1[&ms=...])
void   simulateLoss(uint32_t ms);
// BENCH: the next `reads` reads each have a corrupted block, read again at once — a noisy bus
// (/api/diag/sd?simulate_noise=N).
void   simulateNoise(uint32_t reads);

}  // namespace SdCard
