#pragma once
/* WHAT AN INSTRUMENT MODULE READS (MESURES §448): a file of the SD card, whole in PSRAM — the model of an object of
 * the mold of sound (/mold/<name>.mold, PROPOSITION_MOLD §7 — flat, as a kit's .sfz). An external reads no file (it calls nothing
 * but Imports.cpp): the card reads it FOR the module, and tells the module, while it renders, which data its block
 * was given — the import nidmi_inst_data (Instruments.h). One external for every object; the objects on the SD.
 *
 * The cue names it per block: `instdata=<block>:<path>,…` (a path under one of KINDS' folders). Instruments resolves it when the cue
 * is posted: ready, the entry carries its address; not yet, it ASKS for it and the entry plays silence until the
 * sd-card task has read it (then the posted entries are given it). Three tasks, each alone on its part, as the
 * kits (SfzStore): any task asks and returns at once; the sd-card task reads and frees; the audio task only reads.
 *
 * Kept while room lasts: BUDGET bytes, MAX files; past them the least recently asked that no cue of either slot
 * holds is freed (Instruments::dataInUse). A file written again on the SD (POST /api/fichier volume=sd) is read
 * again, and the cues that hold it are given the new one. 1 MB of PSRAM always stays free (the clips' heads). */
#include <Arduino.h>

namespace InstData {

/* What the store reads, on the SD card: <folder>/<name><ext>. A module's module.json says which it takes (`data`). */
struct Kind { const char* folder; const char* ext; };
constexpr Kind KINDS[] = {{"/mold", ".mold"},     // a mold's model
                          {"/dx7", ".syx"}};      // a DX7 cartridge, 32 voices
constexpr uint8_t  MAX = 8;
constexpr uint8_t  PATH_BYTES = 64;
constexpr size_t   FILE_MAX = 4 * 1024 * 1024;
constexpr size_t   BUDGET = 3 * 1024 * 1024;

/* The kind of a folder, null for a folder it does not read. */
const Kind* kindOf(const char* folder);
/* A path the store takes: <folder>/<name><ext>, a name of letters, digits, - and _ (FAT and a cue say it). */
bool pathOk(const char* path);
/* What an instrument's entry keeps of a path: 4 bytes, never 0 (FNV-1a). The entries are copied whole on the
 * stack of loopTask (8 KB): 64 bytes of path in each of them overflowed it (MESURES §448). */
uint32_t keyOf(const char* path);

// ── Any task but the audio's ─────────────────────────────────────────────────
/* Ready: its address and size. Null: not read (yet) — ask with want(). */
const uint8_t* find(const char* path, uint32_t& bytes);
const uint8_t* find(uint32_t key, uint32_t& bytes);
/* Its path, for a status: "" when the store has forgotten it. */
String pathOf(uint32_t key);
/* Ask the sd-card task to read it (if it is not ready nor being read). Returns at once. */
void want(const char* path);
/* The SD wrote `path` again: what was read of it is read again. */
void refresh(const char* path);
String status();                                    // JSON

// ── The sd-card task ─────────────────────────────────────────────────────────
void serve();

}  // namespace InstData
