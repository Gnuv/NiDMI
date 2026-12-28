#pragma once
/* EXTERNALS: MODULES LOADED APART FROM THE FIRMWARE (MESURES §395-397, §403) — Max's and Pure Data's externals: a
 * module built alone (scripts/externals/build.sh), sent to the card, copied into PSRAM and run
 * from there through the instruction bus (the ESP32-S3's MMU shows the same PSRAM page at 0x3C…
 * for data and 0x42… for code). What it calls in the firmware is bound BY NAME when it loads
 * (Imports.h); what it IS — id, parameters, voices, bus, its module.json — travels in the image.
 *
 * Two uses. A module the firmware does not carry takes one of the EXTERNALS_MAX places after the
 * registry's (Module.h: fxAt / instAt): cues, parameters, learnt CCs, costs and
 * GET /api/audio/modules see it as any other ("external": true). A module of the same id as a
 * built-in one STANDS IN for it while switched on (`use`), the built-in's descriptor kept — what
 * the bench compares (§395-396). At most EXTERNALS_MAX images of either kind.
 *
 * KEPT (§398): a module of its own is stored in storage, FOLDER/<id>.external, written at the silence
 * (Differe, §157). Removing it deletes its file. A stand-in is the bench's: never stored.
 *
 * AS MANY STORED AS STORAGE HOLDS, LOADED AS THE OPEN COMPOSITION NAMES THEM (§404). The card
 * keeps an index of what it stores — each image's head read, never loaded: id, role, its
 * module.json — and DECLARES them all (a composition may name one that is not loaded yet). It
 * loads those the open composition's cues name (fx=, inst=): at boot, when a composition opens,
 * when a cue list arrives — in the storage task (core 0, §242), before the cues are answered,
 * so the first cue finds them. A place is freed only when one is needed, by unloading an external
 * no cue names and none holds. A stored image the firmware no longer takes (another ABI, a name it
 * no longer offers, an id it now carries) is refused and SAID (status → "stored"); its file stays.
 * After two crashes in a row nothing is loaded at boot: an external that crashes the card does
 * not crash it at every boot.
 *
 * ONE IMAGE PER ID, AND TWO IDS NEVER SHARE A NAME (§407). Storage keeps one image per id, for all the
 * compositions. Each composition records the fingerprint (CRC32) of the image it was first followed
 * with, `externals.txt` in its folder (those it names only); followed later with another — another composition replaced it —
 * the card says so (status → "stored" → "other", the console), plays the one it keeps, and records it.
 * An external whose parameters' card names another module already has (a built-in, a loaded or stored
 * external) is refused before anything is written: learnt CCs, automations and setParam name a
 * parameter by that name alone. */
#include <Arduino.h>
#include "Module.h"

namespace Modules {
namespace External {

constexpr const char* FOLDER = "/externals";   // in storage: a card WITHOUT an SD only
/* THE SD FIRST (MESURES §529). An external lives on the SD card. A card that has one keeps NONE in storage: an image
 * sent goes to the SD, whoever sends it and wherever they aimed, and a copy found in storage is deleted as soon as
 * the SD holds that id. Storage is for a card with no SD in its slot. Before (§427-528) storage's copy won, and an
 * app that asked before the SD was read sent Plaits there at each restart: an old Plaits played for good.
 *
 * THE RESERVE ON THE SD CARD (MESURES §427). One composes before knowing which externals one will use: the
 * reserve must always be at hand — the server's (the Salle), and the SD card's when there is one, to compose
 * on the card with no server. SD_FOLDER/<id>.external, filled from a computer or through the card (POST
 * /api/fichier volume=sd, written by the sd-card task). The card indexes it in that task once the card is
 * mounted (each image's head read, a tick's pause between two), DECLARES it with what storage keeps, and loads
 * from it what the open composition names, in the storage task. Deleted there only when asked to (remove). */
constexpr const char* SD_FOLDER = "/externals";   // on the SD card
/* What storage keeps free (§427): an external that would leave less is refused — after the stored externals the
 * open composition does not name have made room, those the SD also holds first. A full LittleFS walked itself
 * for free blocks at every boot, past the task watchdog. */
constexpr size_t STORAGE_MARGIN = 256 * 1024;

/* At boot, once storage is mounted and its task started: the index of what is stored, then the
 * externals the open composition names, loaded by that task — or not (`restoreStored` false:
 * crashes in a row). */
void begin(bool restoreStored);
/* The SD card's reserve, indexed again: new or changed files read, gone ones forgotten; then what the open
 * composition names is loaded. Only those it names are read here; the others one at a time by scanSdNext, false once
 * none is left (§529: 300 of them take 40 s). In the sd-card task only (SdCard.cpp). */
void scanSd();
bool scanSdNext();
/* The sd-card task wrote (`image`, `len` bytes) or deleted (`image` null) SD_FOLDER/<file> — or failed to (`ok`). */
void sdChanged(const char* file, const uint8_t* image, size_t len, bool ok);
/* Does the SD hold `id`? Any task but the audio's. */
bool onSd(const char* id);

/* The open composition's cues changed (a list arrived, a composition opened): load the
 * externals they name, in the storage task; returns once done. */
void follow();

/* THE ARMED CUE (§431): the cue that plays, the armed one or a jump's target changed — the externals they
 * name are loaded in the storage task, the least recently named unloaded when a place or the PSRAM is short.
 * Returns at once: the number of this request, for readyFor. Any task. */
uint32_t prepare();
/* THE LIVE CHAIN (§467): what the live routes (POST /api/audio/fx, /api/audio/inst) ask of the cue that plays —
 * its parameters (fx=, inst=) — is WANTED with the cues' while that cue plays: an external no cue names yet (an
 * effect just put on the cue that plays, its line not yet sent) is loaded, and not unloaded under it. `kind` 0:
 * the effects, 1: the instruments, each its own wish (the last one replaces). Returns the number of the request
 * that loads them (prepare), 0 when all are already loaded — or one is neither carried nor stored (refused now). Any task. */
uint32_t wantLive(uint8_t kind, const String& params);
/* Are the externals of a cue's parameters (fx=, inst=) loaded — or has the follow of request `seq` run,
 * whatever it could load? Lock-free, never the Guard: the sequencer asks it each turn while a jump waits. */
bool readyFor(const String& params, uint32_t seq);

/* From the loop: an external refused for want of a place while the playing cue still held the one it would
 * replace is tried again — once a second while one waits, in the storage task (§429). */
void retryTick(uint32_t nowMs);

/* Take an image (`len` bytes); `id` says which module it was. A stand-in is loaded, never stored.
 * An external of its own is STORED, and loaded at once when a place is free (or freed: one no cue
 * names) — `loaded` says whether; otherwise when a composition that names it opens. Replaces the
 * image of the same id: a stand-in switched off first; a loaded external once no cue holds it.
 * A writer: the web server. False, with the reason, if the image is not one, is of another ABI,
 * calls what this firmware does not offer, is not a valid module (or names parameters another
 * module has), a cue holds the one it replaces, or the PSRAM is short. */
/* `job`: the write on the SD card it became (SdCard::jobStatus), 0 when it is in storage or already there. */
bool load(const uint8_t* image, size_t len, String& id, String& reason, bool* loaded = nullptr, uint32_t* job = nullptr);
/* Remove the external as `id` (a stand-in switched off, a module of its own no cue
 * holds), its PSRAM given back, its stored file deleted. */
bool remove(const char* id, String& reason, uint32_t* job = nullptr);
/* Delete the stored image of `id`, if storage holds one (loaded or not), and its index entry. */
void forget(const char* id);
/* Play the stand-in for `id` in place of the built-in one (true), or the built-in again. */
bool use(const char* id, bool on, String& reason);
/* A stand-in, for a built-in's kind (Modules::INST / Modules::FX index); null if none. Read by the
 * audio task (through instAt / fxAt): one load of a pointer. */
const Module* insteadInst(uint8_t index);
const Module* insteadFx(uint8_t index);
/* The module of its own at loaded place `place` (0..EXTERNALS_MAX-1) of that role, or null. */
const Module* externalAt(Role role, uint8_t place);
/* The module.json of the externals of their own of that role — every one stored, loaded or not,
 * and those loaded without a file — comma-separated, "external": true. */
String declared(Role role);
/* A CRC32 of the same text, without composing it. */
uint32_t declaredCrc(Role role, uint32_t crc);
/* Run the built-in and the stand-in for `id` side by side, `rounds` blocks of 128 frames each,
 * outside the audio task: the cycles of each, and how far their outputs differ (JSON). */
String compare(const char* id, uint16_t rounds);
/* What is loaded, what is stored (each: loaded or not, refused and why), what the boot did, and
 * what the firmware offers to import: JSON. */
String status();
/* THE TEST LANE'S OWN PLACE (§515): one effect more, beside the EXTERNALS_MAX of the cues — Talk, loaded while it speaks
 * and freed after. The registry does not see it: no cue names it, and the same external may be loaded for a cue
 * as well. laneKnows: does the card keep it (storage, SD)? — any task, 20 ms at most, true when it cannot tell.
 * laneLoad and laneRelease: in the storage task only, once the audio task no longer plays what was there. */
bool laneKnows(const char* id);
const Module* laneLoad(const char* id, String& reason);
void laneRelease();
bool laneLoaded(const char* id = nullptr);   // the storage task: is one there (this one)?
const Module* laneModule();                  // its address, always the same: to be compared, not read

/* What an image must be to load here — its format, the ABI, the names the firmware offers (§405):
 * declared with the modules, for the app to say BEFORE sending that one will not load. */
String offer();

}  // namespace External
}  // namespace Modules
