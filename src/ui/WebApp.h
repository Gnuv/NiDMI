#pragma once
// THE WEB APP, IN A PARTITION OF ITS OWN (MESURES §388, PROPOSITION_PARTITION_APP.md of the app repo).
//
// It lived in the firmware (PROGMEM, app_archive.{h,cpp}): 1 MB copied into BOTH OTA slots, a third of
// a XIAO's image. It now has its partition, `webapp` (data, subtype 0x40), written by
// scripts/cartes/embarquer-app.py of the app repo (the format is described there).
//
// SERVED BY MAPPING, NEVER BY READING. The partition is mapped once (esp_partition_mmap): its files
// are read through the flash cache, like the PROGMEM before it and like code that runs — measured
// harmless (MESURES §84). A LittleFS or esp_partition_read burst is a flash OPERATION, which suspends
// the cache: started from core 1 (the web server's) it left the audio unelected ~83 ms (§242).
//
// Checked at boot: the header (magic, format, CRC) at once; the SHA-256 of the content by the storage
// task, on core 0 (StorageIndex::run). Until then the state is `checking`.
//
// Any task may call the readers; the writer is the web server's (POST /api/webapp), one at a time.
#include <Arduino.h>
#include <esp_partition.h>

namespace WebApp {

enum class State : uint8_t {
  Absent,     // no `webapp` partition: the card still has the old table (a USB flash changes it)
  Empty,      // no valid header: never written, or a write interrupted
  Corrupt,    // a header, but its CRC or the content's hash is wrong
  Checking,   // the header is right, the hash is being checked (the first tens of ms)
  Ok,
};

struct File {
  const char*    path;
  const char*    type;
  const uint8_t* data;   // in the mapped partition
  uint32_t       size;
  bool           gz;
};

/** Finds and maps the partition, checks its header, hands the hash to the storage task. Once. */
void begin();

State state();
/** "absent", "empty", "corrupt", "checking", "ok" — or "other-firmware": a valid app built against
 *  another firmware (served all the same, with a banner: Gaël's decision, 02/12). */
const char* stateName();
/** The app's version ("absent" without a valid header) and the firmware it was built against. */
const char* appVersion();
const char* builtFor();
/** True when builtFor() is this firmware's NIDMI_FW_VERSION. */
bool matchesFirmware();

/** A file of the app, by its URL path; `index` gives its place (for the ETag). False when the app
 *  is not Ok or has no such file. */
bool find(const char* path, File& out, uint32_t& index);
/** A short hex of the content's hash: what an ETag names, so a new app is never confirmed old. */
const char* hashTag();

/** The partition (null if absent), and the length of what it holds (header + content; 0 if empty). */
const esp_partition_t* partition();
const uint8_t* mapped();
size_t imageLength();

/** WRITING (POST /api/webapp, raw body). begin: checks the size, announces the flash write, erases the
 *  header sector first — the state is Empty until the end. chunk: in order, the header kept in PSRAM,
 *  the rest written sector by sector as it arrives. end: header checked, content hash checked through
 *  the mapping, the header written LAST. Any failure: abort, the state stays Empty. */
bool writeBegin(size_t total, String& err);
bool writeChunk(const uint8_t* data, size_t len, size_t index, String& err);
bool writeEnd(String& err);
void writeAbort();
bool writing();
/** The last write's failure, for its response (the web server's task only): null clears it. */
void setError(const char* msg, int code = 500);
const char* lastError();
int lastErrorCode();   // 0: no failure

}  // namespace WebApp
