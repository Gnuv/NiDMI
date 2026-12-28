#pragma once
// src/config/SdSpiDisk.h — OUR SD-CARD-OVER-SPI DRIVER.
//
// Why not Arduino's SD library: it demands that CMD8 return the 0x1AA echo and
// gives up otherwise (`goto unknown_card`), without saying why — the board has no
// serial port. The user's card initialises perfectly (CMD0, OCR, ACMD41: raw trace
// in §204) but answers CMD8 with `01 00 00 00 00`; a desktop reader accepts it,
// the library does not. Here CMD8 is a piece of information, not a condition, and
// every failure says at which step it happened.
//
// THE DRIVER GOES FURTHER THAN MOUNTING: it is what reads streamed sounds.
// Multi-block reads (CMD18) in one go, block CRC16 checked: counted, and REJECTED (read
// again) once the card has proven it sends valid ones — a corrupted transfer must never
// reach the audio; a card that sends no valid CRC at all is only counted. A failed block
// is read again. It WRITES too (CMD24, one sector at a time) since the SFZ editor saves its kits
// on the card (MESURES §248) — only the sd-card task, only under /sfz (SdCard::requestWrite).
//
// It plugs into FatFs the way the library does (ff_diskio_register, then
// esp_vfs_fat_register): files are opened through Arduino's `File` API, under the
// mount point.
#include <Arduino.h>
#include <FS.h>
#include <SPI.h>

namespace SdSpiDisk {

/* Initialises the card (400 kHz), mounts it under `mountPoint` ("/sd") and moves to
 * `hz`. False: `reason` names the step that failed. To be called from ITS OWN task
 * (SdCard): initialisation waits for the card, up to 1.5 s. */
bool mount(SPIClass& spi, uint8_t cs, uint32_t hz, const char* mountPoint, String& reason);
void unmount();

bool        mounted();
uint64_t    capacityBytes();
const char* type();              // "SD", "SDHC/SDXC"
uint32_t    cmd8Echo();          // what CMD8 returned (0x1AA: a conforming card)

File open(const char* path);                     // read-only; empty when nothing is mounted
/* Writes a whole file (path under the mount's root: "/sfz/kit/kit.sfz"), its folders created: written
 * beside as `<path>.part`, then swapped in — a card pulled out half-way keeps the old file whole.
 * THE SD-CARD TASK ONLY (SdCard::requestWrite). False with `reason`. */
bool writeFile(const char* path, const uint8_t* data, size_t n, String& reason);
/* The same IN PIECES, for a file too big to hold whole (a long sound, MESURES §432): writeBegin opens
 * `<path>.part`, writeMore appends, writeEnd(true) syncs and swaps it in, writeEnd(false) drops it. One
 * file at a time; a failed writeMore has already dropped the `.part`. THE SD-CARD TASK ONLY. */
bool writeBegin(const char* path, String& reason);
bool writeMore(const uint8_t* data, size_t n, String& reason);
bool writeEnd(bool commit, String& reason);
bool removeFile(const char* path, String& reason);   // one file; a missing one is not a failure. THE SD-CARD TASK ONLY
uint32_t blocksWritten();        // 512-byte blocks written since boot
uint32_t lastWriteBusyUs();      // the last written block's programming time
uint32_t lastWriteSettleUs();    // from the end of its busy time until it answered CMD13
int32_t lastWriteStatus();
const char* lastWriteReinit();   // after a block it went silent: initialising it again ("ok" or why not)
uint32_t writeReinits();
bool writeReset();               // the last writeFile failed because the card reset under it (its FatFs state is stale)       // CMD13 after it (R1<<8 | R2), -1 none, -2 the card no longer answered

/* A folder's entries WITHOUT OPENING THEM (FatFs f_readdir): name, folder or not, size — `visit`
 * returns false to stop. Opening every file to weigh it cost ~7 ms each, the "._" twins a Mac
 * leaves beside each file included: the list of /sfz ran out of time before the last kit (§216).
 * False if the folder cannot be read. */
bool listDir(const char* path, bool (*visit)(const char* name, bool dir, uint32_t size, void* ctx), void* ctx);

// ── For the cluster maps (src/audio/SdClusters.h) ────────────────────────────────────────────────
/* Whole 512-byte sectors, straight from the bus: one transaction, bus-locked, with the driver's retries
 * and CRC checks; no FatFs. False when not mounted or when the read failed. */
bool readSectors(uint8_t* buf, uint32_t sector, uint32_t count);
/* Bumped at every successful mount: a map built before it describes a volume that may no longer be there. */
uint32_t generation();
/* Bumped by whatever changes what the card holds: a mount, and each file we write (SdCard's folder lists). */
uint32_t contentGeneration();
/* BENCH: makes every map stale, as a remount would (/api/diag/sd?simulate_stale=1). */
void bumpGeneration();
struct FsGeometry { uint8_t fatBits; uint32_t fatBase, dataBase, clusterSectors, nEntries; };
/* The mounted volume's geometry; false for anything but FAT16/FAT32 with 512-byte sectors. */
bool fsGeometry(FsGeometry& out);
/* A file's first cluster and size ("/samples/x.wav", under the mount point). */
bool fileStart(const char* path, uint32_t& startCluster, uint32_t& bytes);

// Counters, since the mount.
uint32_t blocksRead();           // 512-byte blocks read
uint32_t crcErrors();            // CRC16 mismatches
uint32_t crcRejected();          // ... of which the block was read again (once the card has proven its CRCs)
uint32_t retries();              // blocks read again after a failure
/* The clock the bus runs at NOW: it falls back by itself (halved, 5 MHz at the lowest) when
 * reads must be done again in a burst — a loose wire at 40 or 20 MHz — and stays there. */
uint32_t frequency();
uint32_t fallbacks();            // how many times it fell back since the mount
/* Reads that failed after ALL their attempts: in a row (`failStreak`, back to 0 at the next
 * success) and since the mount. The first failure makes SdCard CHECK the card (probe): a
 * reader that fails stops reading, so no streak builds up by itself. */
uint32_t failStreak();
uint32_t failTotal();
String failedAttemptsJson();      // the last failed attempts: sector, step, task (diagnostic)
/* Reads sector 0, with all the driver's attempts: does the card still answer? A success
 * puts `failStreak` back to 0. The supervisor (SdCard) asks it after any failed read, five
 * times a quarter of a second apart. */
bool     probe();
/* BENCH: for the next `ms` milliseconds every read fails on purpose, without touching the bus —
 * what a card pulled out then pushed back looks like to everything above
 * (/api/diag/sd?simulate_loss=1[&ms=...]). */
void simulateOutage(uint32_t ms);
/* BENCH: the next `reads` reads each have their first block corrupted (bad CRC), like a noisy
 * bus — each is read again and succeeds; a burst of them makes the bus clock fall back
 * (/api/diag/sd?simulate_noise=N). */
void simulateNoise(uint32_t reads);

}  // namespace SdSpiDisk
