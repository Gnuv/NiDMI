#include "WebApp.h"
#include "../audio/AudioEngine.h"     // ecritureFlashDebut/Fin
#include "../config/StorageIndex.h"   // run(): the hash on core 0
#include "../server/ServerCore.h"     // nidmi_ws_pousser
#include <esp_heap_caps.h>
#include <mbedtls/sha256.h>
#include <string.h>

#if defined(__has_include)
#  if __has_include("../nidmi_fw_version.h")
#    include "../nidmi_fw_version.h"
#  endif
#endif
#ifndef NIDMI_FW_VERSION
#define NIDMI_FW_VERSION "dev"
#endif

namespace WebApp {
namespace {

constexpr uint32_t HEADER = 0x1000;
constexpr uint32_t ENTRY = 20;
constexpr uint32_t SECTOR = 0x1000;
constexpr uint32_t FORMAT = 1;
const char MAGIC[8] = {'N', 'I', 'D', 'M', 'I', 'W', 'E', 'B'};

const esp_partition_t* s_part = nullptr;
const uint8_t* s_map = nullptr;
esp_partition_mmap_handle_t s_handle;
volatile State s_state = State::Absent;
uint32_t s_payload = 0, s_count = 0;
char s_app[40] = "absent";
char s_fw[64] = "";
char s_tag[17] = "";
bool s_begun = false;

// The write in progress (the web server's, one at a time).
uint8_t* s_head = nullptr;      // the header sector, kept until the end (PSRAM)
size_t s_total = 0, s_erased = 0, s_next = 0;
bool s_writing = false;

uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

/* CRC-32 as zlib computes it (reflected, 0xEDB88320, ~0 in and out): what embarquer-app.py writes.
 * Bitwise: 4 KB once per boot or write, no table to keep. */
uint32_t crc32(const uint8_t* p, size_t n, size_t skipAt) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    uint8_t b = (i >= skipAt && i < skipAt + 4) ? 0 : p[i];
    c ^= b;
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}

/* The header alone: magic, format, CRC, and that the content fits in the partition. */
bool headerOk(const uint8_t* h, size_t room) {
  if (memcmp(h, MAGIC, 8) != 0 || rd32(h + 8) != FORMAT) return false;
  if (crc32(h, HEADER, 12) != rd32(h + 12)) return false;
  const uint32_t plen = rd32(h + 16), count = rd32(h + 20);
  return plen > 0 && HEADER + (size_t)plen <= room && (size_t)count * ENTRY <= plen;
}

/* The content's hash, read through the mapping in small copies: the SHA accelerator may use DMA,
 * which cannot read mapped flash. */
bool payloadHashOk(const uint8_t* h, const uint8_t* payload, uint32_t plen) {
  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  uint8_t buf[512];
  for (uint32_t i = 0; i < plen; i += sizeof buf) {
    const uint32_t k = (plen - i < sizeof buf) ? plen - i : sizeof buf;
    memcpy(buf, payload + i, k);
    mbedtls_sha256_update(&ctx, buf, k);
  }
  uint8_t out[32];
  mbedtls_sha256_finish(&ctx, out);
  mbedtls_sha256_free(&ctx);
  return memcmp(out, h + 32, 32) == 0;
}

/* Copies the header's fields; the state is left to the caller. */
void adopt(const uint8_t* h) {
  s_payload = rd32(h + 16);
  s_count = rd32(h + 20);
  memcpy(s_app, h + 64, sizeof s_app); s_app[sizeof s_app - 1] = 0;
  memcpy(s_fw, h + 104, sizeof s_fw);  s_fw[sizeof s_fw - 1] = 0;
  static const char* X = "0123456789abcdef";
  for (int i = 0; i < 8; i++) { s_tag[2 * i] = X[h[32 + i] >> 4]; s_tag[2 * i + 1] = X[h[32 + i] & 15]; }
  s_tag[16] = 0;
}

void forget() {
  s_payload = s_count = 0;
  strcpy(s_app, "absent");
  s_fw[0] = s_tag[0] = 0;
}

void announce() {
  char t[40];
  snprintf(t, sizeof t, "NIDMI_WEBAPP:%s", stateName());
  nidmi_ws_pousser(t);
}

/* Run by the storage task (core 0): the hash of the whole content, once per boot. */
void checkAtBoot() {
  if (s_state != State::Checking) return;
  s_state = payloadHashOk(s_map, s_map + HEADER, s_payload) ? State::Ok : State::Corrupt;
  if (s_state == State::Ok) Serial.printf("[webapp] app %s (firmware %s), %u fichiers, %u o\n",
                                          s_app, s_fw, (unsigned)s_count, (unsigned)(HEADER + s_payload));
  else Serial.println("[webapp] empreinte fausse : page de secours");
  announce();
}

}  // namespace

void begin() {
  if (s_begun) return;
  s_begun = true;
  s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "webapp");
  if (!s_part) { s_state = State::Absent; Serial.println("[webapp] pas de partition webapp (ancienne table)"); return; }
  const void* p = nullptr;
  if (esp_partition_mmap(s_part, 0, s_part->size, ESP_PARTITION_MMAP_DATA, &p, &s_handle) != ESP_OK) {
    s_part = nullptr; s_state = State::Absent;
    Serial.println("[webapp] projection refusee (pages du cache epuisees ?)");
    return;
  }
  s_map = (const uint8_t*)p;
  if (memcmp(s_map, MAGIC, 8) != 0) { s_state = State::Empty; return; }
  if (!headerOk(s_map, s_part->size)) { s_state = State::Corrupt; return; }
  adopt(s_map);
  s_state = State::Checking;
  StorageIndex::run(checkAtBoot, false);
}

State state() { return s_state; }

const char* stateName() {
  switch (s_state) {
    case State::Absent:   return "absent";
    case State::Empty:    return "empty";
    case State::Corrupt:  return "corrupt";
    case State::Checking: return "checking";
    case State::Ok:       return matchesFirmware() ? "ok" : "other-firmware";
  }
  return "?";
}

const char* appVersion() { return s_app; }
const char* builtFor() { return s_fw; }
bool matchesFirmware() { return strcmp(s_fw, NIDMI_FW_VERSION) == 0; }
const char* hashTag() { return s_tag; }
const esp_partition_t* partition() { return s_part; }
const uint8_t* mapped() { return s_map; }
size_t imageLength() { return (s_state == State::Ok || s_state == State::Checking) ? HEADER + s_payload : 0; }
bool writing() { return s_writing; }

static char s_err[176] = "";
static int s_errCode = 0;
void setError(const char* msg, int code) {
  if (!msg) { s_err[0] = 0; s_errCode = 0; return; }
  if (s_errCode) return;                  // the first cause is the one said
  strlcpy(s_err, msg, sizeof s_err);
  s_errCode = code;
}
const char* lastError() { return s_err; }
int lastErrorCode() { return s_errCode; }

bool find(const char* path, File& out, uint32_t& index) {
  if (s_state != State::Ok) return false;
  const uint8_t* e = s_map + HEADER;
  const size_t end = HEADER + s_payload;
  for (uint32_t i = 0; i < s_count; i++, e += ENTRY) {
    const uint32_t po = rd32(e), to = rd32(e + 4), dof = rd32(e + 8), size = rd32(e + 12);
    if (po >= end || to >= end || dof + size > end) return false;
    if (strcmp((const char*)s_map + po, path) == 0) {
      out = {(const char*)s_map + po, (const char*)s_map + to, s_map + dof, size, (rd32(e + 16) & 1) != 0};
      index = i;
      return true;
    }
  }
  return false;
}

// ── Writing ────────────────────────────────────────────────────────────────────────────────────

void writeAbort() {
  if (!s_writing) return;
  s_writing = false;
  if (s_head) { heap_caps_free(s_head); s_head = nullptr; }
  AudioEngine::ecritureFlashFin();
  announce();
}

bool writeBegin(size_t total, String& err) {
  if (!s_part) { err = "pas de partition webapp : la carte a l'ancienne table (flash USB)"; return false; }
  if (s_writing) writeAbort();   // a send cut short left its write open: one writer, the newest wins
  if (total <= HEADER || total > s_part->size) {
    err = "taille " + String((unsigned)total) + " o : la partition en tient " + String((unsigned)s_part->size);
    return false;
  }
  s_head = (uint8_t*)heap_caps_malloc(HEADER, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_head) { err = "memoire"; return false; }
  s_writing = true;
  s_total = total; s_next = 0; s_erased = HEADER;
  AudioEngine::ecritureFlashDebut();
  // The header first: from here until the end, the partition says Empty (the rescue page serves).
  s_state = State::Empty;
  forget();
  if (esp_partition_erase_range(s_part, 0, SECTOR) != ESP_OK) { err = "effacement de l'en-tete"; writeAbort(); return false; }
  announce();
  return true;
}

bool writeChunk(const uint8_t* data, size_t len, size_t index, String& err) {
  if (!s_writing) { err = "pas d'ecriture en cours"; return false; }
  if (index != s_next || index + len > s_total) { err = "morceau hors d'ordre"; writeAbort(); return false; }
  s_next = index + len;
  if (index < HEADER) {                       // the header sector: kept, written last
    const size_t k = (HEADER - index < len) ? HEADER - index : len;
    memcpy(s_head + index, data, k);
    data += k; len -= k; index += k;
  }
  if (!len) return true;
  while (s_erased < index + len) {            // erase the sectors this chunk reaches, one at a time
    if (esp_partition_erase_range(s_part, s_erased, SECTOR) != ESP_OK) { err = "effacement"; writeAbort(); return false; }
    s_erased += SECTOR;
  }
  if (esp_partition_write(s_part, index, data, len) != ESP_OK) { err = "ecriture"; writeAbort(); return false; }
  return true;
}

bool writeEnd(String& err) {
  if (!s_writing) { err = "pas d'ecriture en cours"; return false; }
  if (s_next != s_total) { err = "envoi incomplet"; writeAbort(); return false; }
  if (!headerOk(s_head, s_part->size) || HEADER + rd32(s_head + 16) != s_total) {
    err = "en-tete invalide (ce n'est pas un .webapp)"; writeAbort(); return false;
  }
  // Read back THROUGH THE MAPPING: a stale cache would be caught here, not served.
  if (!payloadHashOk(s_head, s_map + HEADER, rd32(s_head + 16))) {
    err = "empreinte fausse apres ecriture"; writeAbort(); return false;
  }
  if (esp_partition_write(s_part, 0, s_head, HEADER) != ESP_OK) { err = "ecriture de l'en-tete"; writeAbort(); return false; }
  if (memcmp(s_map, s_head, HEADER) != 0) { err = "en-tete relu different"; writeAbort(); return false; }
  adopt(s_map);
  s_state = State::Ok;
  s_writing = false;
  heap_caps_free(s_head); s_head = nullptr;
  AudioEngine::ecritureFlashFin();
  Serial.printf("[webapp] nouvelle app %s (firmware %s)\n", s_app, s_fw);
  announce();
  return true;
}

}  // namespace WebApp
