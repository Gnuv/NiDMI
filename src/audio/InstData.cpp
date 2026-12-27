/* WHAT AN INSTRUMENT MODULE READS — see InstData.h (MESURES §448). */
#include "InstData.h"

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Instruments.h"
#include "PsramArray.h"
#include "../config/SdCard.h"
#include "../server/WebDebugConsole.h"

namespace InstData {
namespace {

enum State : uint8_t { FREE = 0, WANTED, READING, READY, FAILED, RETIRING };

struct File_ {
  char      path[PATH_BYTES] = {};
  uint32_t  key = 0;              // keyOf(path)
  uint8_t*  data = nullptr;
  uint32_t  bytes = 0;
  uint32_t  asked = 0;            // millis() of the last find/want: the least recent goes first
  uint32_t  ms = 0;               // how long its read took
  State     state = FREE;
  char      reason[48] = {};
};
File_ (&files)[MAX] = psramArray<File_, MAX>();

StaticSemaphore_t lockBuffer;
SemaphoreHandle_t lockHandle = nullptr;
portMUX_TYPE      initMux = portMUX_INITIALIZER_UNLOCKED;

struct Guard {
  Guard() {
    if (!lockHandle) {
      portENTER_CRITICAL(&initMux);
      if (!lockHandle) lockHandle = xSemaphoreCreateMutexStatic(&lockBuffer);
      portEXIT_CRITICAL(&initMux);
    }
    xSemaphoreTake(lockHandle, portMAX_DELAY);
  }
  ~Guard() { xSemaphoreGive(lockHandle); }
};

File_* byKey(uint32_t key) {
  for (File_& f : files) if (f.state != FREE && f.key == key) return &f;
  return nullptr;
}

File_* byPath(const char* path) {
  for (File_& f : files) if (f.state != FREE && !strcmp(f.path, path)) return &f;
  return nullptr;
}

size_t held() {
  size_t n = 0;
  for (const File_& f : files) if (f.data) n += f.bytes;
  return n;
}

/* Free the least recently asked file no cue holds; false if none. Out of the Guard while Instruments looks:
 * marked RETIRING first, so that find() no longer hands it out. */
bool retireOne(const File_* keep) {
  File_* pick = nullptr;
  {
    Guard g;
    for (File_& f : files)
      if (&f != keep && (f.state == READY || f.state == FAILED) && (!pick || f.asked < pick->asked)) pick = &f;
    if (!pick) return false;
    if (pick->state == FAILED) { *pick = File_(); return true; }
    pick->state = RETIRING;
  }
  if (Instruments::dataInUse(pick->data)) {
    Guard g;
    pick->state = READY;
    pick->asked = millis();         // held: not the one to look at next
    return false;
  }
  Guard g;
  heap_caps_free(pick->data);
  NIDMI_WEB_LOG("[instdata] %s libéré (%u o)", pick->path, (unsigned)pick->bytes);
  *pick = File_();
  return true;
}

void readOne(File_& slot, const String& path) {
  const uint32_t t0 = millis();
  String reason;
  uint8_t* buf = nullptr;
  size_t n = 0;
  File f = SdCard::open(path.c_str());
  if (!f || f.isDirectory()) reason = "introuvable sur la SD";
  else {
    n = f.size();
    if (!n || n > FILE_MAX) reason = String("taille refusée (") + (unsigned)(FILE_MAX / 1024) + " Ko au plus)";
    else {
      // room: the budget, then the PSRAM with its margin — freeing what no cue holds, the oldest first
      for (;;) {
        bool fits;
        { Guard g; fits = held() + n <= BUDGET; }
        fits = fits && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > n + 1024 * 1024;
        if (fits || !retireOne(&slot)) break;
      }
      { Guard g; if (held() + n > BUDGET) reason = "budget des données d'instrument atteint"; }
      if (!reason.length() && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > n + 1024 * 1024)
        buf = (uint8_t*)heap_caps_aligned_alloc(16, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!reason.length() && !buf) reason = "mémoire : la PSRAM de la carte est pleine";
      size_t got = 0;
      while (buf && got < n) {
        const size_t k = f.read(buf + got, (n - got) < 16384 ? (n - got) : 16384);
        if (!k) break;
        got += k;
        vTaskDelay(1);                                      // core 0's IDLE task
      }
      if (buf && got != n) { heap_caps_free(buf); buf = nullptr; reason = "lecture incomplète"; }
    }
    f.close();
  }
  Guard g;
  slot.ms = millis() - t0;
  if (buf) {
    slot.data = buf; slot.bytes = n; slot.state = READY; slot.reason[0] = 0;
  } else {
    slot.state = FAILED;
    strlcpy(slot.reason, reason.c_str(), sizeof slot.reason);
  }
  NIDMI_WEB_LOG("[instdata] %s : %s (%u o, %lu ms)", slot.path, buf ? "lu" : slot.reason, (unsigned)n,
                (unsigned long)slot.ms);
}

}  // namespace

uint32_t keyOf(const char* path) {
  uint32_t h = 2166136261u;
  for (const char* k = path ? path : ""; *k; k++) { h ^= (uint8_t)*k; h *= 16777619u; }
  return h ? h : 1;
}

const Kind* kindOf(const char* folder) {
  for (const Kind& k : KINDS) if (!strcmp(folder, k.folder)) return &k;
  return nullptr;
}
bool pathOk(const char* path) {
  const String c = path ? path : "";
  const Kind* k = kindOf(c.substring(0, c.indexOf('/', 1)).c_str());
  if (!k || c.length() >= PATH_BYTES || !c.endsWith(k->ext)) return false;
  const String dir = String(k->folder) + "/";
  const size_t end = c.length() - strlen(k->ext);
  if (end <= dir.length()) return false;
  for (size_t i = dir.length(); i < end; i++) {
    const char ch = c[i];
    if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_') return false;   // flat: no folder, no dot
  }
  return true;
}

const uint8_t* find(const char* path, uint32_t& bytes) {
  Guard g;
  File_* f = byPath(path);
  if (!f || f->state != READY) return nullptr;
  f->asked = millis();
  bytes = f->bytes;
  return f->data;
}

const uint8_t* find(uint32_t key, uint32_t& bytes) {
  Guard g;
  File_* f = byKey(key);
  if (!f || f->state != READY) return nullptr;
  f->asked = millis();
  bytes = f->bytes;
  return f->data;
}

String pathOf(uint32_t key) {
  Guard g;
  File_* f = byKey(key);
  return f ? String(f->path) : String();
}

void want(const char* path) {
  if (!pathOk(path)) return;
  bool ask = false;
  {
    Guard g;
    File_* f = byPath(path);
    if (f && (f->state == READY || f->state == WANTED || f->state == READING || f->state == RETIRING)) return;
    if (!f) for (File_& x : files) if (x.state == FREE) { f = &x; break; }
    if (!f) {   // every place taken: the oldest failure gives its place, else the read waits for one
      for (File_& x : files) if (x.state == FAILED && (!f || x.asked < f->asked)) f = &x;
    }
    if (!f) {
      NIDMI_WEB_LOG("[instdata] %s : %u fichiers déjà gardés", path, (unsigned)MAX);
      return;
    }
    *f = File_();
    strlcpy(f->path, path, sizeof f->path);
    f->key = keyOf(path);
    f->state = WANTED;
    f->asked = millis();
    ask = true;
  }
  if (ask) SdCard::requestInstData();
}

void refresh(const char* path) {
  {
    Guard g;
    File_* f = byPath(path);
    if (!f) return;
    if (f->state == FAILED) { f->state = WANTED; f->reason[0] = 0; }
    else if (f->state == READY) f->state = WANTED;   // read again; its old data is freed once nothing holds it
    else return;
  }
  SdCard::requestInstData();
}

void serve() {
  for (;;) {
    File_* slot = nullptr;
    String path;
    uint8_t* old = nullptr;
    {
      Guard g;
      for (File_& f : files) if (f.state == WANTED) { slot = &f; break; }
      if (!slot) break;
      slot->state = READING;
      path = slot->path;
      old = slot->data;            // a refresh: kept until the new one is read and handed over
      slot->data = nullptr;
      slot->bytes = 0;
    }
    readOne(*slot, path);
    Instruments::dataReady();                            // the posted entries that wait for it are given it
    /* A refresh: the cues that held the old data were given the new one (or keep the old if the read failed —
     * then it stays theirs, never freed under them); freed once nothing holds it. */
    if (old) {
      int k = 0;
      for (; k < 200 && Instruments::dataInUse(old); k++) vTaskDelay(pdMS_TO_TICKS(25));
      if (k < 200) heap_caps_free(old);
      else NIDMI_WEB_LOG("[instdata] %s : l'ancienne version reste tenue, gardée", path.c_str());
    }
  }
}

String status() {
  Guard g;
  String j = "{\"budget\":" + String((unsigned)BUDGET) + ",\"held\":" + String((unsigned)held()) + ",\"files\":[";
  bool first = true;
  static const char* NAMES[] = {"free", "wanted", "reading", "ready", "failed", "retiring"};
  for (const File_& f : files) {
    if (f.state == FREE) continue;
    char b[200];
    snprintf(b, sizeof b, "%s{\"path\":\"%s\",\"state\":\"%s\",\"bytes\":%u,\"ms\":%lu,\"reason\":\"%s\"}",
             first ? "" : ",", f.path, NAMES[f.state], (unsigned)f.bytes, (unsigned long)f.ms, f.reason);
    j += b;
    first = false;
  }
  return j + "]}";
}

}  // namespace InstData
