/* Externals: modules loaded apart from the firmware (MESURES §395-398, §404): see External.h. */
#include "External.h"
#include "Imports.h"
#include "../Instruments.h"
#include "../Effects.h"
#include "../PsramArray.h"
#include "../ProcessCosts.h"
#include "../../config/EcrituresDifferees.h"
#include "../../config/StorageIndex.h"
#include "../../mapping/CueStore.h"
#include "../../mapping/Repertoire.h"
#include "../../server/WebDebugConsole.h"
#include "../../server/ServerCore.h"   // nidmi_ws_pousser
#include "../../config/SdCard.h"
#include "../../config/SdSpiDisk.h"
#include <LittleFS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>
#include <esp_mmu_map.h>
#include <esp_cache.h>
#include <esp_timer.h>
#include <esp_cpu.h>
#include <esp_rom_crc.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <vector>

namespace Modules {
namespace External {
namespace {

/* The image's head, written by scripts/externals/pack.py. */
struct Head {
  char     magic[4];       // "NMIM"
  uint16_t version;        // of this format: 3
  uint16_t abi;            // Imports::ABI it was built for
  uint32_t base;           // the address it was linked at
  uint32_t text;           // its code's size: where its data starts
  uint32_t size;           // its whole size (its .bss: zeros)
  uint32_t relocs;         // words to relocate (their offsets follow the image)
  uint32_t header;         // the offset of the module's header
  uint32_t imports;        // names it calls (NUL-terminated, after the offsets)
  uint32_t source;         // bytes of its SOURCE at the end, a ZIP (format 3, §405): never read by the card
};
/* An image of another format said as what it is: one of before the source travelled with it (§405) is
 * rebuilt from its module's folder; anything else is not an external. */
String formatRefused(const Head& h) {
  if (memcmp(h.magic, "NMIM", 4)) return "pas un external";
  return String("external du format ") + h.version + ", ce firmware lit le format 3 — le reconstruire";
}
/* A word pointing at IMPORT_BASE + IMPORT_STEP * i (+ an addend) calls import i (build.sh). */
constexpr uint32_t IMPORT_BASE = 0x43000000, IMPORT_STEP = 0x1000;
constexpr uint16_t IMPORTS_MAX = 64;
constexpr uint8_t  VOICES_MAX = 8;          // Instruments::VOICES_MAX
constexpr uint8_t  ZONES_MAX = 32;          // FaustModule.h

/* The module's header (module_image.cpp): its operations, then what it is. */
struct ImageHeader {
  uint32_t      magic, version, bytes;
  CreateFn      create;
  ComputeFn     compute;
  ClearFn       clear;
  SetFn         set;
  NoteFn        note;
  ReadFn        read;
  IdleFn        idle;
  const Module* module;     // its descriptor (in the image's data)
  const char*   declared;   // its module.json, as the card declares it
};

struct Slot {
  uint8_t*      data = nullptr;   // the image, through the data bus
  uint8_t*      exec = nullptr;   // the same bytes, through the instruction bus
  uint32_t      size = 0, text = 0, relocs = 0, imports = 0;
  const Module* builtin = nullptr;  // a stand-in: the built-in it stands for
  uint8_t       index = 0;          // … its index in Modules::INST or Modules::FX
  const char*   declared = nullptr; // a module of its own: its module.json
  Module        loaded;
  volatile bool ready = false;      // a module of its own, seen by the registry
  int64_t       loadUs = 0;
  size_t        psramTaken = 0;
  bool          stored = false;     // a module of its own: its image is kept in storage
  uint32_t      usedMs = 0;         // the last time the cue that plays or the armed cue named it (§431)
};
Slot (&slots)[EXTERNALS_MAX] = psramArray<Slot, EXTERNALS_MAX>();   // in PSRAM (§431)
Slot (&laneSlots)[1] = psramArray<Slot, 1>();   // the test lane's own place (§515): the registry never sees it
const Module* volatile standingInst[INST_COUNT > 0 ? INST_COUNT : 1] = {};
const Module* volatile standingFx[FX_COUNT > 0 ? FX_COUNT : 1] = {};

const Module* volatile& standingOf(const Slot& s) {
  return s.builtin->role == INST_ROLE ? standingInst[s.index] : standingFx[s.index];
}
/* The built-in module `id` of the registry (never a loaded one). */
const Module* builtinOf(const char* id, uint8_t& index) {
  for (uint8_t i = 0; i < INST_COUNT; i++) if (!strcmp(INST[i]->id, id)) { index = i; return INST[i]; }
  for (uint8_t i = 0; i < FX_COUNT; i++) if (!strcmp(FX[i]->id, id)) { index = i; return FX[i]; }
  return nullptr;
}
/* Loads, removals and the boot's restoring never cross: the web server and the storage task. */
SemaphoreHandle_t lock() {
  static SemaphoreHandle_t v = xSemaphoreCreateMutex();
  return v;
}
struct Guard {
  Guard()  { xSemaphoreTake(lock(), portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(lock()); }
};
/* What the boot did, for status(): a JSON array's items. */
String restored;
bool   restoreSkipped = false;

/* THE INDEX OF WHAT STORAGE KEEPS (§404): each image's head read, never loaded. */
std::shared_ptr<char> psramCopy(const String& t) {
  char* p = (char*)heap_caps_malloc(t.length() + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) memcpy(p, t.c_str(), t.length() + 1);
  // Its control block in PSRAM too (§478): one per external of the reserve, a hundred and more.
  return std::shared_ptr<char>(p, [](char* q) { if (q) heap_caps_free(q); }, PsramAllocator<char>());
}
struct Stored {
  String id, file;                  // its id; its file's name in FOLDER
  Role   role = FX_ROLE;
  std::shared_ptr<char> declared;   // its module.json as the card declares it, in PSRAM
  String refused;                   // why this firmware will never take it ("" if it does)
  String failed;                    // why its last loading failed (PSRAM, no place…)
  std::shared_ptr<char> names;      // its parameters' card names, "wf_drive,wf_bias", in PSRAM (§407)
  uint32_t crc = 0;                 // its image's fingerprint (§407)
  String other;                     // the open composition was installed with another image of it (§407)
  bool   sd = false;                // its image lives in the SD card's reserve, not in storage (§427)
  size_t bytes = 0;                 // its file's size
};
std::vector<Stored> shelf;          // under the Guard
Stored* shelved(const char* id) {
  for (Stored& x : shelf) if (x.id == id) return &x;
  return nullptr;
}

String storedPath(const char* id) { return String(FOLDER) + "/" + id + ".external"; }
/* An id a file may be named by. */
bool fileId(const char* id) {
  for (const char* c = id; *c; c++)
    if (!isalnum((unsigned char)*c) && *c != '-' && *c != '_') return false;
  return *id;
}
Slot* slotOf(const char* id) {
  for (Slot& s : slots) if (s.data && !strcmp(s.loaded.id, id)) return &s;
  return nullptr;
}
/* The kind (place + 1) Instruments / Effects know a module of its own by. */
uint8_t kindOf(const Slot& s) {
  const uint8_t place = (uint8_t)(&s - slots);
  return (s.loaded.role == INST_ROLE ? INST_COUNT : FX_COUNT) + place + 1;
}
/* Free a module of its own's voices and DSPs; false while a cue holds it. */
bool releaseVoices(const Slot& s) {
  return s.loaded.role == INST_ROLE ? Instruments::releaseKind(kindOf(s)) : Effects::releaseKind(kindOf(s));
}
void publishLoaded();
void release(Slot& s) {
  s.ready = false;
  __sync_synchronize();
  if (s.data) heap_caps_free(s.data);
  s = Slot();
  publishLoaded();   // every path that frees a place says so: readyFor() trusted a stale list (MESURES 450)
}
bool cstrIn(const char* p, const uint8_t* lo, size_t n) {
  return p >= (const char*)lo && memchr(p, 0, (const char*)lo + n - p);
}

}  // namespace

const Module* insteadInst(uint8_t index) { return index < INST_COUNT ? standingInst[index] : nullptr; }
const Module* insteadFx(uint8_t index) { return index < FX_COUNT ? standingFx[index] : nullptr; }

const Module* externalAt(Role role, uint8_t place) {
  if (place >= EXTERNALS_MAX) return nullptr;
  const Slot& s = slots[place];
  return (s.ready && s.loaded.role == role) ? &s.loaded : nullptr;
}

template <typename F> static void eachDeclared(Role role, F say) {
  Guard g;
  for (const Slot& s : slots)
    if (s.ready && s.loaded.role == role && s.declared) say(s.declared);
  // Stored, not loaded (§404): a composition may name it — the card loads it then.
  for (const Stored& x : shelf)
    if (x.role == role && x.declared && !x.refused.length() && !slotOf(x.id.c_str())) say(x.declared.get());
}

String declared(Role role) {
  String j;
  eachDeclared(role, [&](const char* text) { if (j.length()) j += ","; j += text; });
  return j;
}

uint32_t declaredCrc(Role role, uint32_t crc) {
  eachDeclared(role, [&](const char* text) { crc = esp_rom_crc32_le(crc, (const uint8_t*)text, strlen(text) + 1); });
  return crc;
}

namespace {

/* `lane`: into that place instead of the registry's (§515) — an effect, no name to defend, nothing published. */
bool loadImage(const uint8_t* image, size_t len, String& id, String& reason, Slot* lane = nullptr) {
  Head h;
  if (len < sizeof h) { reason = "image trop courte"; return false; }
  memcpy(&h, image, sizeof h);
  if (memcmp(h.magic, "NMIM", 4) || h.version != 3) { reason = formatRefused(h); return false; }
  if (h.abi != Imports::ABI) {
    reason = String("image de l'ABI ") + h.abi + ", ce firmware offre l'ABI " + Imports::ABI;
    return false;
  }
  const size_t namesAt = sizeof h + (size_t)h.size + (size_t)h.relocs * 4;
  if (h.text > h.size || h.header + sizeof(ImageHeader) > h.size || h.source > len || namesAt > len - h.source
      || h.imports > IMPORTS_MAX) {
    reason = "image incohérente";
    return false;
  }
  // Its imports, bound by name before anything is allocated: a missing one refuses the image.
  const void* bound[IMPORTS_MAX];
  const char* name = (const char*)image + namesAt;
  const char* end = (const char*)image + len - h.source;   // its source after the names
  for (uint32_t i = 0; i < h.imports; i++) {
    const char* z = (const char*)memchr(name, 0, end - name);
    if (!z) { reason = "noms d'imports tronqués"; return false; }
    bound[i] = Imports::find(name);
    if (!bound[i]) { reason = String("le firmware n'offre pas ") + name; return false; }
    name = z + 1;
  }

  const int64_t t0 = esp_timer_get_time();
  const size_t free0 = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  uint8_t* d = (uint8_t*)heap_caps_aligned_alloc(32, h.size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!d) { reason = String(h.size) + " o de PSRAM indisponibles"; return false; }
  const size_t psramTaken = free0 - heap_caps_get_free_size(MALLOC_CAP_SPIRAM);   // before an old image is freed
  auto refuse = [&](const String& why) { heap_caps_free(d); reason = why; return false; };
  memcpy(d, image + sizeof h, h.size);

  // The same PSRAM through the instruction bus.
  esp_paddr_t paddr = 0;
  mmu_target_t target;
  void* x = nullptr;
  esp_err_t e = esp_mmu_vaddr_to_paddr(d, &paddr, &target);
  if (e == ESP_OK) e = esp_mmu_paddr_to_vaddr(paddr, target, MMU_VADDR_INSTRUCTION, &x);
  if (e != ESP_OK || !x) return refuse(String("pas d'alias d'instructions pour la PSRAM (") + esp_err_to_name(e) + ")");

  // Relocate: into the code by the code alias, into the data by the data alias, an import to the
  // firmware's own. Nothing else: an image holds no address of a firmware.
  const uint8_t* offs = image + sizeof h + h.size;
  for (uint32_t i = 0; i < h.relocs; i++) {
    uint32_t off, v;
    memcpy(&off, offs + 4 * i, 4);
    if (off + 4 > h.size) return refuse("relocation hors de l'image");
    memcpy(&v, d + off, 4);
    if (v >= h.base && v < h.base + h.text)       v = v - h.base + (uint32_t)x;
    else if (v >= h.base && v <= h.base + h.size) v = v - h.base + (uint32_t)d;   // <=: one past an array's end
    else if (v >= IMPORT_BASE && v < IMPORT_BASE + IMPORT_STEP * h.imports) {
      const uint32_t k = (v - IMPORT_BASE) / IMPORT_STEP;
      v = (uint32_t)bound[k] + (v - IMPORT_BASE - IMPORT_STEP * k);
    } else {
      return refuse(String("adresse absolue 0x") + String(v, HEX) + " ni dans l'image ni importée");
    }
    memcpy(d + off, &v, 4);
  }
  // Written through the data cache: to the PSRAM, then the instruction cache forgets the page.
  esp_cache_msync(d, h.size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA |
                             ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  esp_cache_msync(x, h.size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST |
                             ESP_CACHE_MSYNC_FLAG_UNALIGNED);

  // What it is: its descriptor, read through the data alias, every pointer inside the image.
  ImageHeader ih;
  memcpy(&ih, d + h.header, sizeof ih);
  const uint8_t* lo = d;
  const size_t n = h.size;
  auto inside = [&](const void* p, size_t bytes) { return p >= lo && (const uint8_t*)p + bytes <= lo + n; };
  if (ih.magic != 0x444F4D4E || ih.version != 3 || !inside(ih.module, sizeof(Module)) || !cstrIn(ih.declared, lo, n))
    return refuse("en-tête du module refusé (version 3 attendue)");
  Module m = *ih.module;
  if (!cstrIn(m.id, lo, n) || !cstrIn(m.prefix, lo, n) || !fileId(m.id) || strlen(m.id) > 31)
    return refuse("identifiant du module illisible");
  id = m.id;
  if (m.role > INST_ROLE || m.paramCount > PARAMS_MAX || m.paramCount > ZONES_MAX ||
      m.busCount > BUS_MAX || m.bytes != ih.bytes || (m.paramCount && !inside(m.params, m.paramCount * sizeof(Param))) ||
      (m.busCount && !inside(m.bus, m.busCount * sizeof(BusOut))) ||
      (m.role == INST_ROLE && (m.outputs < 1 || m.outputs > 2 || m.voicesMax > VOICES_MAX || !m.voicesDef)))
    return refuse(id + " : descripteur hors des bornes du firmware (" + PARAMS_MAX + " réglages, " + VOICES_MAX + " voix)");
  for (uint8_t i = 0; i < m.paramCount; i++)
    if (!cstrIn(m.params[i].id, lo, n) || !cstrIn(m.params[i].name, lo, n) ||
        (m.params[i].zone && !cstrIn(m.params[i].zone, lo, n)))
      return refuse(id + " : réglage illisible");
  m.create = ih.create; m.compute = ih.compute; m.clear = ih.clear; m.set = ih.set;
  m.note = m.role == INST_ROLE ? ih.note : nullptr;
  m.read = m.busCount ? ih.read : nullptr;
  m.idle = ih.idle;

  const int64_t workUs = esp_timer_get_time() - t0;   // the work, not the waits for the audio below

  uint8_t index = 0;
  const Module* builtin = lane ? nullptr : builtinOf(m.id, index);
  Slot* s = lane ? lane : slotOf(m.id);
  if (lane) {
    if (m.role != FX_ROLE) return refuse(id + " : un instrument, pas un signal de test");
  } else if (builtin) {
    // A STAND-IN: the built-in's descriptor, this image's operations.
    if (builtin->role != m.role || builtin->bytes != m.bytes)
      return refuse(id + " : pas le même module que l'intégré (" + m.bytes + " o d'état, l'intégré " + builtin->bytes + ")");
    if (s && standingOf(*s)) return refuse(id + " chargé joue : l'éteindre d'abord");
  } else {
    // A MODULE OF ITS OWN: its parameters' card names are its alone.
    for (uint8_t i = 0; i < m.paramCount; i++) {
      uint8_t mi = 0, pi = 0;
      const bool taken = m.role == INST_ROLE ? findInstParam(m.params[i].name, mi, pi) : findParam(m.params[i].name, mi, pi);
      const Module* owner = !taken ? nullptr : (m.role == INST_ROLE ? instAt(mi) : fxAt(mi));
      if (owner && !(s && owner == &s->loaded))
        return refuse(id + " : le réglage " + m.params[i].name + " est déjà celui de " + owner->id);
    }
    if (findInst(m.id) && !(s && s->loaded.role == INST_ROLE)) return refuse(id + " : déjà un instrument de ce nom");
    if (find(m.id) && !(s && s->loaded.role == FX_ROLE)) return refuse(id + " : déjà un effet de ce nom");
    if (s && !releaseVoices(*s)) return refuse(id + " : une cue le tient — l'arrêter d'abord");
  }
  if (!s) for (Slot& z : slots) if (!z.data) { s = &z; break; }
  if (!s) return refuse(String(EXTERNALS_MAX) + " externals au plus");
  vTaskDelay(pdMS_TO_TICKS(20));   // a block the audio task may still be in has ended
  release(*s);

  s->builtin = builtin;
  s->index = index;
  if (builtin) {
    s->loaded = *builtin;
    s->loaded.create = m.create; s->loaded.compute = m.compute; s->loaded.clear = m.clear;
    s->loaded.set = m.set; s->loaded.note = builtin->role == INST_ROLE ? m.note : nullptr;
    s->loaded.read = builtin->busCount ? m.read : nullptr;
  } else {
    s->loaded = m;
    s->declared = ih.declared;
  }
  s->data = d; s->exec = (uint8_t*)x; s->size = h.size; s->text = h.text; s->relocs = h.relocs;
  s->imports = h.imports;
  s->loadUs = workUs;
  s->psramTaken = psramTaken;
  if (!builtin && !lane) {
    const uint8_t kind = kindOf(*s) - 1;
    ProcessCosts::forget(m.role == INST_ROLE ? ProcessCosts::INST + kind : ProcessCosts::FX + kind);
    __sync_synchronize();
    s->ready = true;
    publishLoaded();
  }
  return true;
}

}  // namespace

namespace {

/* What an image IS, read from its head without loading it (§404) — what loadImage checks before
 * relocating: its format, its ABI, its imports, its id and role, its module.json. */
bool peek(const uint8_t* image, size_t len, String& id, Role& role, String& declaredText, String& reason,
          String* names = nullptr) {
  Head h;
  if (len < sizeof h) { reason = "image trop courte"; return false; }
  memcpy(&h, image, sizeof h);
  if (memcmp(h.magic, "NMIM", 4) || h.version != 3) { reason = formatRefused(h); return false; }
  if (h.abi != Imports::ABI) {
    reason = String("image de l'ABI ") + h.abi + ", ce firmware offre l'ABI " + Imports::ABI;
    return false;
  }
  const size_t namesAt = sizeof h + (size_t)h.size + (size_t)h.relocs * 4;
  if (h.text > h.size || h.header + sizeof(ImageHeader) > h.size || h.source > len || namesAt > len - h.source
      || h.imports > IMPORTS_MAX) {
    reason = "image incohérente";
    return false;
  }
  const char* name = (const char*)image + namesAt;
  const char* end = (const char*)image + len - h.source;   // its source after the names
  for (uint32_t i = 0; i < h.imports; i++) {
    const char* z = (const char*)memchr(name, 0, end - name);
    if (!z) { reason = "noms d'imports tronqués"; return false; }
    if (!Imports::find(name)) { reason = String("le firmware n'offre pas ") + name; return false; }
    name = z + 1;
  }
  // A pointer of the image as it was linked: an offset in it.
  const uint8_t* d = image + sizeof h;
  auto offsetOf = [&](uint32_t p, size_t bytes, size_t& off) {
    if (p < h.base || p - h.base + bytes > h.size) return false;
    off = p - h.base;
    return true;
  };
  auto text = [&](uint32_t p, String& out) {
    size_t off = 0;
    if (!offsetOf(p, 1, off) || !memchr(d + off, 0, h.size - off)) return false;
    out = (const char*)(d + off);
    return true;
  };
  ImageHeader ih;
  memcpy(&ih, d + h.header, sizeof ih);
  size_t mo = 0;
  if (ih.magic != 0x444F4D4E || ih.version != 3 || !offsetOf((uint32_t)ih.module, sizeof(Module), mo) ||
      !text((uint32_t)ih.declared, declaredText)) {
    reason = "en-tête du module refusé (version 3 attendue)";
    return false;
  }
  Module m;
  memcpy(&m, d + mo, sizeof m);
  if (!text((uint32_t)m.id, id) || !fileId(id.c_str()) || id.length() > 31) { reason = "identifiant du module illisible"; return false; }
  if (m.role > INST_ROLE) { reason = id + " : rôle inconnu"; return false; }
  role = m.role;
  if (names) {
    // Its parameters' card names (§407), read where the image keeps them.
    *names = String();
    size_t po = 0;
    if (m.paramCount > PARAMS_MAX || (m.paramCount && !offsetOf((uint32_t)m.params, m.paramCount * sizeof(Param), po))) {
      reason = id + " : réglages illisibles";
      return false;
    }
    for (uint8_t i = 0; i < m.paramCount; i++) {
      Param p;
      memcpy(&p, d + po + i * sizeof(Param), sizeof p);
      String name;
      if (!text((uint32_t)p.name, name)) { reason = id + " : réglage illisible"; return false; }
      if (names->length()) *names += ",";
      *names += name;
    }
  }
  return true;
}

/* A card name of `names` ("a,b") another module already has — a built-in, a loaded external, a stored one of
 * another id (§407): learnt CCs, automations and setParam name a parameter by it alone. "" if none. */
String clash(const String& id, Role role, const String& names) {
  for (int at = 0; at < (int)names.length();) {
    int end = names.indexOf(',', at);
    if (end < 0) end = names.length();
    const String name = names.substring(at, end);
    at = end + 1;
    uint8_t mi = 0, pi = 0;
    const bool taken = role == INST_ROLE ? findInstParam(name.c_str(), mi, pi) : findParam(name.c_str(), mi, pi);
    const Module* owner = !taken ? nullptr : (role == INST_ROLE ? instAt(mi) : fxAt(mi));
    if (owner && id != owner->id) return id + " : le réglage " + name + " est déjà celui de " + owner->id;
    for (const Stored& y : shelf) {
      if (y.id == id || y.role != role || !y.names || y.refused.length()) continue;
      const String theirs = String(",") + y.names.get() + ",";
      if (theirs.indexOf("," + name + ",") >= 0) return id + " : le réglage " + name + " est déjà celui de " + y.id;
    }
  }
  return String();
}

uint32_t crcOf(const uint8_t* p, size_t n) { return esp_rom_crc32_le(0, p, (uint32_t)n); }
String hex8(uint32_t v) {
  char b[9];
  snprintf(b, sizeof b, "%08x", (unsigned)v);
  return b;
}

/* WHAT THE OPEN COMPOSITION WAS INSTALLED WITH (§407): `externals.txt` in its folder, a line "<id> <crc32>"
 * per external it names — those only: one it no longer names leaves, and the file with the last one.
 * Recorded the first time the composition names it; an image of another fingerprint there later — another
 * version, put by another composition — is said once, then recorded: the card plays the one it keeps, there
 * is one per id. Read again at each follow (never kept: a file deleted stays deleted). Under the Guard, in
 * the storage task (it reads the flash). */
const char* RECORD = "externals.txt";
String recordFolder;
std::vector<std::pair<String, uint32_t>> record;
void readRecord() {
  const String folder = Repertoire::dossierOuvert();
  recordFolder = folder;
  record.clear();
  std::shared_ptr<char> t;
  size_t n = 0;
  if (!folder.length() || !Differe::lire((folder + "/" + RECORD).c_str(), t, n)) return;
  const String text(t.get(), (unsigned)n);
  for (int at = 0; at < (int)text.length();) {
    int end = text.indexOf('\n', at);
    if (end < 0) end = text.length();
    String line = text.substring(at, end);
    at = end + 1;
    line.trim();
    const int sp = line.indexOf(' ');
    if (line.startsWith("#") || sp <= 0) continue;
    record.push_back({line.substring(0, sp), (uint32_t)strtoul(line.substring(sp + 1).c_str(), nullptr, 16)});
  }
}
void writeRecord() {
  if (!recordFolder.length()) return;
  if (record.empty()) { Differe::supprimerFichier((recordFolder + "/" + RECORD).c_str()); return; }
  String text = "# the externals this composition was installed with: id, crc32 of its image (MESURES 407)\n";
  for (const auto& r : record) text += r.first + " " + hex8(r.second) + "\n";
  Differe::poserFichierCopie((recordFolder + "/" + RECORD).c_str(), text.c_str(), text.length());
}

/* The externals the open composition's cues name: the first field of each fx= and inst= item. */
String paramOf(const String& params, const char* key) {
  const String k = String(key) + "=";
  for (int at = 0; at < (int)params.length();) {
    int end = params.indexOf(';', at);
    if (end < 0) end = params.length();
    String kv = params.substring(at, end);
    kv.trim();
    if (kv.startsWith(k)) return kv.substring(k.length());
    at = end + 1;
  }
  return String();
}
/* The module ids a cue's parameters name (fx=, inst=), each once, into `ids`; `shelfOnly`: those the
 * card stores alone (under the Guard). */
void idsOf(const String& params, std::vector<String>& ids, bool shelfOnly) {
  for (const char* key : {"fx", "inst"}) {
    const String list = paramOf(params, key);
    for (int at = 0; at < (int)list.length();) {
      int end = list.indexOf(',', at);
      if (end < 0) end = list.length();
      String item = list.substring(at, end);
      item.trim();
      const int colon = item.indexOf(':');
      const String id = colon < 0 ? item : item.substring(0, colon);
      if (id.length() && (!shelfOnly || shelved(id.c_str())) && std::find(ids.begin(), ids.end(), id) == ids.end())
        ids.push_back(id);
      at = end + 1;
    }
  }
}
std::vector<String> named(bool shelfOnly = true) {
  std::vector<String> ids;
  const int n = Cues::nombre();
  for (int i = 0; i < n; i++) {
    Cues::Cue c;
    if (Cues::lire(i, c)) idsOf(c.params, ids, shelfOnly);
  }
  return ids;
}
/* WHAT THE CARD LOADS (§431): the externals of the cue that plays, of the ARMED cue — the one GO plays —
 * and of a cue a jump waits for. Not every cue of the composition: a long piece that changes engine at
 * every cue names as many as it likes. Under the Guard. */
/* THE LIVE WISH (§467): the last chain each live route asked of the cue that plays, and that cue. */
SemaphoreHandle_t liveMutex() { static SemaphoreHandle_t m = xSemaphoreCreateMutex(); return m; }
String liveWish[2];
int    liveCue[2] = {-1, -1};

std::vector<String> wanted() {
  std::vector<String> ids;
  int idx[3];
  Cues::preparedIndices(idx);
  for (int i : idx) {
    Cues::Cue c;
    if (i >= 0 && Cues::lire(i, c)) idsOf(c.params, ids, true);
  }
  /* What the live routes ask of the cue that plays — not once another cue plays. */
  xSemaphoreTake(liveMutex(), portMAX_DELAY);
  for (uint8_t k = 0; k < 2; k++)
    if (liveCue[k] >= 0 && liveCue[k] == idx[0]) idsOf(liveWish[k], ids, true);
  xSemaphoreGive(liveMutex());
  return ids;
}

/* A place for one more external: a free one, or one whose external none of `keep` is and no cue
 * holds — unloaded. False if none. */
/* Unload the external none of `keep` is, no cue holds, the least recently named (§431). False if none. */
bool evictOne(const std::vector<String>& keep) {
  bool tried[EXTERNALS_MAX] = {};
  for (;;) {
    Slot* pick = nullptr;
    for (Slot& z : slots) {
      if (!z.data || z.builtin || tried[&z - slots] || std::find(keep.begin(), keep.end(), String(z.loaded.id)) != keep.end()) continue;
      if (!pick || (int32_t)(z.usedMs - pick->usedMs) < 0) pick = &z;
    }
    if (!pick) return false;
    tried[pick - slots] = true;
    if (!releaseVoices(*pick)) continue;   // a voice of a slot still holds it: the next one
    const String gone = pick->loaded.id;
    pick->ready = false;
    __sync_synchronize();
    vTaskDelay(pdMS_TO_TICKS(20));   // a block the audio task may still be in has ended
    release(*pick);
    NIDMI_WEB_LOG("[externals] %s déchargé : ni la cue qui joue ni la cue armée ne le nomment", gone.c_str());
    return true;
  }
}
bool makeRoom(const std::vector<String>& keep) {
  for (Slot& z : slots) if (!z.data) return true;
  return evictOne(keep);
}
/* PSRAM KEPT FREE (§431): an external loads only while this much stays — the least recently named
 * ones go first. Kits, clip heads and samples live there too. */
constexpr size_t PSRAM_MARGIN = 1024 * 1024;

/* An image of the SD card's reserve, read whole into PSRAM: 16 KB at a time, a tick's pause after each (core 0's
 * IDLE task). From the sd-card task (its index) or the storage task (loading) — never async_tcp nor the loop. */
bool readSd(const String& file, std::shared_ptr<char>& image, size_t& n, String& reason) {
  File f = SdCard::open((String(SD_FOLDER) + "/" + file).c_str());
  if (!f || f.isDirectory()) { reason = "introuvable sur la SD"; return false; }
  n = f.size();
  if (!n || n > 1024 * 1024) { f.close(); reason = "taille refusée"; return false; }
  char* b = (char*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!b) { f.close(); reason = "PSRAM indisponible"; return false; }
  image = std::shared_ptr<char>(b, [](char* q) { heap_caps_free(q); });
  size_t got = 0;
  while (got < n) {
    const size_t k = f.read((uint8_t*)b + got, (n - got) < 16384 ? (n - got) : 16384);
    if (!k) break;
    got += k;
    vTaskDelay(1);
  }
  f.close();
  if (got != n) { reason = "lecture incomplète sur la SD"; return false; }
  return true;
}

/* A stored external's image, from storage or the SD card. In the storage task. */
bool readStored(const Stored& x, std::shared_ptr<char>& image, size_t& n, String& reason) {
  if (x.sd) return readSd(x.file, image, n, reason);
  if (Differe::lire((String(FOLDER) + "/" + x.file).c_str(), image, n)) return true;
  reason = "illisible";
  return false;
}
/* A stored external, loaded from its file. Under the Guard. */
bool loadStored(Stored& x) {
  std::shared_ptr<char> image;
  size_t n = 0;
  String id, reason;
  const bool ok = readStored(x, image, n, reason) && loadImage((const uint8_t*)image.get(), n, id, reason);
  if (!ok && !reason.length()) reason = "illisible";
  x.failed = ok ? String() : reason;
  if (Slot* s = ok ? slotOf(id.c_str()) : nullptr) s->stored = true;
  if (ok) NIDMI_WEB_LOG("[externals] %s chargé%s (la composition ouverte le nomme)", x.id.c_str(), x.sd ? " depuis la SD" : "");
  else    NIDMI_WEB_LOG("[externals] %s non chargé : %s", x.id.c_str(), reason.c_str());
  return ok;
}

/* An external refused for want of a place (§429): the places were held by externals the composition no longer
 * names but a voice of the playing cue still holds — freed when that cue leaves. Tried again by retryTick. */
volatile bool waiting = false;

/* What a jump waits for (§431): each follow done says the request it served, and what is loaded is
 * published for the sequencer, which never takes the Guard. */
volatile uint32_t requested = 0, served = 0;
/* One follow queued at a time (§431): a script that arms another cue every 100 ms asks ten times a second —
 * the follow that runs serves the last wish, the others are not queued behind it. */
volatile bool followQueued = false;
portMUX_TYPE loadedMux = portMUX_INITIALIZER_UNLOCKED;
constexpr uint8_t ID_MAX = 40;
struct Id { char s[ID_MAX]; };
Id (&loadedIds)[EXTERNALS_MAX] = psramArray<Id, EXTERNALS_MAX>();    // loaded, of their own
void publishLoaded() {
  portENTER_CRITICAL(&loadedMux);   // nothing below allocates
  uint8_t n = 0;
  for (const Slot& z : slots)
    if (z.data && !z.builtin && z.ready && n < EXTERNALS_MAX) strlcpy(loadedIds[n++].s, z.loaded.id, ID_MAX);
  for (; n < EXTERNALS_MAX; n++) loadedIds[n].s[0] = 0;
  portEXIT_CRITICAL(&loadedMux);
}

/* The externals of the cue that plays, of the armed cue, of the cue a jump waits for — loaded (§431). The
 * least recently named go when a place or the PSRAM is short. Under the Guard. */
void followLocked() {
  const uint32_t serving = requested;
  const std::vector<String> want = wanted();
  const uint32_t now = millis();
  for (Slot& z : slots)
    if (z.data && !z.builtin && std::find(want.begin(), want.end(), String(z.loaded.id)) != want.end()) z.usedMs = now;
  bool wait = false;
  for (const String& id : want) {
    if (requested != serving && followQueued) break;   // armed elsewhere meanwhile: the next follow serves it
    Stored* x = shelved(id.c_str());
    if (!x || x->refused.length() || slotOf(id.c_str())) continue;
    bool room = makeRoom(want);
    while (room && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < x->bytes + PSRAM_MARGIN && evictOne(want)) {}
    if (room && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < x->bytes + PSRAM_MARGIN) {
      const String why = "PSRAM : " + String((unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024)) +
                         " Ko libres, il en faut " + String((unsigned)((x->bytes + PSRAM_MARGIN) / 1024)) + " (1 Mo reste libre)";
      if (x->failed != why) NIDMI_WEB_LOG("[externals] %s non chargé : %s", id.c_str(), why.c_str());
      x->failed = why;
      continue;
    }
    if (!room) {
      const size_t mine = std::count_if(want.begin(), want.end(), [](const String& w) { return shelved(w.c_str()) && !shelved(w.c_str())->refused.length(); });
      // More than the places: said. Fewer: a place is held by one a voice of a slot still holds, until it leaves.
      const String why = mine > EXTERNALS_MAX ? String("la cue qui joue et la cue armée en nomment plus de ") + EXTERNALS_MAX
                                               : String("en attente d'une place : une cue qui sonne encore tient les autres");
      if (x->failed != why) NIDMI_WEB_LOG("[externals] %s non chargé : %s", id.c_str(), why.c_str());
      x->failed = why;
      if (mine <= EXTERNALS_MAX) wait = true;
      continue;
    }
    if (loadStored(*x)) if (Slot* z = slotOf(id.c_str())) z->usedMs = now;
  }
  publishLoaded();
  served = serving;
  waiting = wait;
  readRecord();
  const std::vector<String> names = named();   // the record is the composition's, every cue
  bool dirty = false;
  for (const String& id : names) {
    Stored* x = shelved(id.c_str());
    if (!x || x->refused.length()) continue;
    auto r = std::find_if(record.begin(), record.end(), [&](const std::pair<String, uint32_t>& e) { return e.first == id; });
    if (r == record.end()) { record.push_back({id, x->crc}); dirty = true; }
    else if (r->second != x->crc) {
      x->other = "la composition a été installée avec une autre version de " + id + " (" + hex8(r->second) +
                 ") ; la carte porte " + hex8(x->crc) + ", qu'elle joue";
      NIDMI_WEB_LOG("[externals] %s", x->other.c_str());
      r->second = x->crc;
      dirty = true;
    }
  }
  const size_t had = record.size();
  record.erase(std::remove_if(record.begin(), record.end(), [&](const std::pair<String, uint32_t>& e) {
    return std::find(names.begin(), names.end(), e.first) == names.end(); }), record.end());
  if (dirty || record.size() != had) writeRecord();
}

/* The index of what storage keeps: every file read, its head checked. Under the Guard. */
void scan() {
  shelf.erase(std::remove_if(shelf.begin(), shelf.end(), [](const Stored& y) { return !y.sd; }), shelf.end());
  File dir = LittleFS.open(FOLDER);
  if (!dir || !dir.isDirectory()) return;
  std::vector<String> files;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile())
    if (!f.isDirectory() && String(f.name()).endsWith(".external")) files.push_back(f.name());
  dir.close();
  for (const String& file : files) {
    /* A tick's pause per file, as the walk of storage (§242): a hundred externals read in one go held
     * core 0 past the task watchdog's 5 s (IDLE0), and the card rebooted at every start. */
    vTaskDelay(1);
    Stored x;
    x.file = file;
    std::shared_ptr<char> image;
    size_t n = 0;
    String decl;
    const bool read = Differe::lire((String(FOLDER) + "/" + file).c_str(), image, n);
    x.bytes = n;
    if (!read) x.refused = "illisible";
    else if (String names; peek((const uint8_t*)image.get(), n, x.id, x.role, decl, x.refused, &names)) {
      uint8_t bi = 0;
      x.crc = crcOf((const uint8_t*)image.get(), n);
      // The SD holds it: storage's copy goes (§529).
      if (const Stored* y = shelved(x.id.c_str()); y && y->sd) { Differe::supprimerFichier((String(FOLDER) + "/" + file).c_str()); continue; }
      if (builtinOf(x.id.c_str(), bi)) x.refused = "le firmware porte désormais " + x.id;
      else if (shelved(x.id.c_str())) x.refused = x.id + " : déjà rangé sous " + shelved(x.id.c_str())->file;
      else if ((x.refused = clash(x.id, x.role, names)).length()) {}
      else { x.declared = psramCopy(decl); x.names = psramCopy(names); }
    }
    if (!x.id.length()) x.id = file.substring(0, file.length() - strlen(".external"));
    if (x.refused.length()) NIDMI_WEB_LOG("[externals] %s refusé : %s", file.c_str(), x.refused.c_str());
    PsramSmallAllocs ps;   // the copy's Strings in PSRAM (§478)
    shelf.push_back(x);
  }
}

/* THE BOOT, in the storage task (core 0, §242): the index, then what the open composition names. */
void boot() {
  Guard g;
  scan();
  if (!restoreSkipped) followLocked();
  restored = "";
  for (const Stored& x : shelf) {
    if (restored.length()) restored += ",";
    restored += "{\"file\":\"" + x.file + "\"";
    if (x.refused.length())          restored += ",\"error\":\"" + x.refused + "\"";
    else if (slotOf(x.id.c_str()))   restored += ",\"loaded\":\"" + x.id + "\"";
    else if (x.failed.length())      restored += ",\"error\":\"" + x.failed + "\"";
    else                             restored += ",\"stored\":\"" + x.id + "\"";
    restored += "}";
  }
}
void followJob() {
  followQueued = false;   // a wish from now on queues the next follow
  Guard g;
  followLocked();
}

/* Delete `id`'s file and its index entry. Under the Guard. */
void forgetLocked(const char* id) {
  Stored* x = shelved(id);
  const String path = String(FOLDER) + "/" + (x ? x->file : String(id) + ".external");
  if (x) shelf.erase(shelf.begin() + (x - shelf.data()));
  std::shared_ptr<char> t;
  size_t n = 0, size = 0;
  bool deleted = false;
  const bool held = Differe::attente(path.c_str(), t, n, deleted) ? !deleted : StorageIndex::fileSize(path.c_str(), size);
  if (held) Differe::supprimerFichier(path.c_str());
}

/* ROOM IN STORAGE (§427): what LittleFS uses, from its last measure, plus what was handed to the writes since
 * (the measure is taken again at the silence after them) — an external whose blocks would leave less than
 * STORAGE_MARGIN is refused, once the stored externals no cue of the open composition names have made room (the
 * server's reserve keeps them). Said in the console. A card without an SD only (§529). Under the Guard. */
long   pending = 0;
/* Are the externals handed over all written, and measured since? (§516: "the measure has changed" was the test — one that
 * came back to a value already seen counted Talk twice, and refused it.) */
bool allMeasured(const StorageIndex::Stats& st) {
  if (!st.fresh) return false;
  bool waiting = false;
  Differe::visiterAttente(FOLDER, [](const char*, size_t, bool, void* c) { *(bool*)c = true; }, &waiting);
  return !waiting;
}
size_t blocksOf(size_t bytes) { return ((bytes + 4095) / 4096 + 1) * 4096; }   // its blocks and its entry, roughly
bool isGenerator(const char* decl) { return strstr(decl, "\"generator\":true") != nullptr; }
bool roomFor(size_t len, const String& id, String& why) {
  const StorageIndex::Stats st = StorageIndex::stats();
  if (!st.measured || !st.total) return true;                // not measured yet: the write itself says
  if (allMeasured(st)) pending = 0;
  long need = (long)blocksOf(len);
  if (Stored* old = shelved(id.c_str()); old && !old->sd) need -= (long)blocksOf(old->bytes);   // replaced: its blocks go
  auto fits = [&] { return (long)st.used + pending + need + (long)STORAGE_MARGIN <= (long)st.total; };
  const std::vector<String> want = named();
  // Passes: unloaded ones, then loaded ones (an upload loads its external at once) if no voice holds them — never
  // one a cue names.
  // A GENERATOR (Talk, §515) is asked for outside the cues, by hand: only once nothing else can go.
  auto tool = [](const Stored& y) { return y.declared && isGenerator(y.declared.get()); };
  for (int pass = 0; pass < 3 && !fits(); pass++)
    for (size_t i = 0; i < shelf.size() && !fits();) {
      Stored& y = shelf[i];
      Slot* s = slotOf(y.id.c_str());
      const bool spare = !y.sd && y.id != id && tool(y) == (pass == 2) && (pass == 1 ? (s && !s->builtin) : !s) &&
                         std::find(want.begin(), want.end(), y.id) == want.end();
      if (!spare) { i++; continue; }
      if (s) {
        if (!releaseVoices(*s)) { i++; continue; }           // held by a voice: kept
        s->ready = false;
        __sync_synchronize();
        vTaskDelay(pdMS_TO_TICKS(20));
        release(*s);
      }
      const String gone = y.id;
      pending -= (long)blocksOf(y.bytes);
      NIDMI_WEB_LOG("[externals] %s retiré de la mémoire interne pour faire de la place (la réserve du serveur le garde)", gone.c_str());
      forgetLocked(gone.c_str());                            // its entry erased: shelf[i] is the next one
    }
  if (!fits()) {
    why = "mémoire interne pleine : " + String((unsigned)(st.total / 1024)) + " Ko, dont " + String((unsigned)(STORAGE_MARGIN / 1024)) +
          " gardés libres — mettre une carte SD : les externals y vivent";
    return false;
  }
  pending += need;
  return true;
}

}  // namespace

namespace {
/* An image of `id` that is not `crc` leaves its place, unless a voice still holds it (then at the next start). */
void unloadOther(const char* id, uint32_t loadedCrc, uint32_t crc) {
  Slot* s = slotOf(id);
  if (!s || s->builtin || loadedCrc == crc || !releaseVoices(*s)) return;
  s->ready = false;
  __sync_synchronize();
  vTaskDelay(pdMS_TO_TICKS(20));   // a block the audio task may still be in has ended
  release(*s);
}
/* THE SD FIRST (§529): it holds `id`, so storage does not keep its copy — an old one there played in place of the
 * SD's, for good. Under the Guard. */
void dropStorageCopy(const char* id, uint32_t sdCrc) {
  const Stored* y = shelved(id);
  if (!y || y->sd) return;
  const uint32_t old = y->crc;
  NIDMI_WEB_LOG("[externals] %s retiré de la mémoire interne : la SD le porte", id);
  forgetLocked(id);
  unloadOther(id, old, sdCrc);
}
}  // namespace

void sdChanged(const char* file, const uint8_t* image, size_t len, bool ok) {
  String id = file;
  if (!id.endsWith(".external")) return;
  id = id.substring(0, id.length() - strlen(".external"));
  {
    Guard g;
    Stored* y = shelved(id.c_str());
    const uint32_t old = y ? y->crc : 0;
    if (!ok) {                                        // what the SD holds now: read again by the scan that follows
      if (y && y->sd) shelf.erase(shelf.begin() + (y - shelf.data()));
      return;
    }
    if (!image) {                                     // deleted
      if (y && y->sd) shelf.erase(shelf.begin() + (y - shelf.data()));
      unloadOther(id.c_str(), old, ~old);
    } else {
      Stored x;
      String decl, names;
      uint8_t bi = 0;
      if (!peek(image, len, x.id, x.role, decl, x.refused, &names) || x.id != id || builtinOf(id.c_str(), bi)) return;
      x.crc = crcOf(image, len);
      if (y && !y->sd) forgetLocked(id.c_str());
      else if (y) shelf.erase(shelf.begin() + (y - shelf.data()));
      if (y) unloadOther(id.c_str(), old, x.crc);
      PsramSmallAllocs ps;                            // the entry's Strings in PSRAM (§478)
      x.file = file;
      x.sd = true;
      x.bytes = len;
      x.declared = psramCopy(decl);
      x.names = psramCopy(names);
      shelf.push_back(x);
    }
  }
  nidmi_ws_pousser("NIDMI_MODULES");                   // the tabs ask GET /api/audio/modules again
}

/* THE COMPOSITION'S FIRST (§529): 300 externals take 40 s to read. Those the open composition names are read at
 * once and loaded, the others one by one after the sounds (scanSdNext): a cue played at power-on waits for neither. */
namespace {
struct Entry { String file; size_t size; };
std::vector<Entry> toRead;                          // sd-card task only
unsigned readCount = 0;                             // read since the last announce

/* One more of the SD's externals read and declared, out of the Guard (the SD takes its time): one the open composition
 * names if there is one (`namedOnly`: nothing else). False: none left. */
bool readNext(bool namedOnly) {
  if (!SdCard::mounted()) { toRead.clear(); return false; }
  if (toRead.empty()) return false;
  size_t at = 0;
  bool first = false;
  {
    const std::vector<String> want = named(false);      // of all its cues, known to the shelf or not
    for (size_t i = 0; i < toRead.size() && !first; i++)
      for (const String& id : want) if (toRead[i].file == id + ".external") { at = i; first = true; break; }
  }
  if (namedOnly && !first) return false;
  const Entry f = toRead[at];
  toRead.erase(toRead.begin() + at);
  vTaskDelay(1);
  std::shared_ptr<char> image;
  size_t n = 0;
  Stored x;
  x.file = f.file;
  x.sd = true;
  String decl, names, why;
  if (!readSd(f.file, image, n, why)) { NIDMI_WEB_LOG("[externals] SD : %s illisible : %s", f.file.c_str(), why.c_str()); return true; }
  x.bytes = n;
  if (!peek((const uint8_t*)image.get(), n, x.id, x.role, decl, x.refused, &names)) {
    NIDMI_WEB_LOG("[externals] SD : %s refusé : %s", f.file.c_str(), x.refused.c_str());
    return true;
  }
  x.crc = crcOf((const uint8_t*)image.get(), n);
  {
    Guard g;
    uint8_t bi = 0;
    if (const Stored* y = shelved(x.id.c_str()); y && y->sd) return true;                    // one per id
    if (builtinOf(x.id.c_str(), bi)) return true;                                           // the firmware carries it
    dropStorageCopy(x.id.c_str(), x.crc);
    if ((why = clash(x.id, x.role, names)).length()) { NIDMI_WEB_LOG("[externals] SD : %s refusé : %s", f.file.c_str(), why.c_str()); return true; }
    x.declared = psramCopy(decl);
    x.names = psramCopy(names);
    PsramSmallAllocs ps;   // the copy's Strings in PSRAM: the SD's reserve holds a hundred and more (§478)
    shelf.push_back(x);
  }
  readCount++;
  if (first && !namedOnly) follow();                // the composition was opened since the scan
  return true;
}
}  // namespace

bool scanSdNext() {
  if (readNext(false)) return true;
  if (!readCount) return false;
  unsigned onSd = 0;
  { Guard g; for (const Stored& y : shelf) onSd += y.sd; }
  NIDMI_WEB_LOG("[externals] réserve de la SD : %u external(s), %u nouveau(x)", onSd, readCount);
  readCount = 0;
  nidmi_ws_pousser("NIDMI_MODULES");                // the tabs ask GET /api/audio/modules again
  follow();                                         // a stored copy that left, an external late to its cue
  return false;
}

void scanSd() {
  toRead.clear();
  if (!SdCard::mounted()) return;
  std::vector<Entry> files;
  SdSpiDisk::listDir(SD_FOLDER, [](const char* name, bool dir, uint32_t size, void* ctx) {
    String n = name;
    const int sl = n.lastIndexOf('/');
    if (sl >= 0) n = n.substring(sl + 1);
    if (!dir && !n.startsWith(".") && n.endsWith(".external") && size)
      static_cast<std::vector<Entry>*>(ctx)->push_back({n, (size_t)size});
    return true;
  }, &files);
  // What changed: SD entries whose file is gone or another size leave.
  std::vector<Entry> fresh;
  bool changed = false;
  {
    Guard g;
    for (size_t i = 0; i < shelf.size();) {
      Stored& y = shelf[i];
      if (!y.sd) { i++; continue; }
      const bool kept = std::any_of(files.begin(), files.end(), [&](const Entry& f) { return f.file == y.file && f.size == y.bytes; });
      if (kept) { i++; continue; }
      shelf.erase(shelf.begin() + i);
      changed = true;
    }
    for (const Entry& f : files) {
      const bool known = std::any_of(shelf.begin(), shelf.end(), [&](const Stored& y) {
        return y.sd && y.file == f.file; });
      if (!known) fresh.push_back(f);
    }
  }
  toRead = std::move(fresh);
  bool named = false;
  while (readNext(true)) named = true;
  if (changed || named) nidmi_ws_pousser("NIDMI_MODULES");   // the tabs ask GET /api/audio/modules again
  follow();                                         // what the open composition names, loaded from it
}

bool load(const uint8_t* image, size_t len, String& id, String& reason, bool* loaded, uint32_t* job) {
  Guard g;
  if (loaded) *loaded = false;
  if (job) *job = 0;
  Role role = FX_ROLE;
  String decl, names;
  if (!peek(image, len, id, role, decl, reason, &names)) return false;
  uint8_t bi = 0;
  if (builtinOf(id.c_str(), bi)) {
    // A STAND-IN: the bench's, loaded, never stored.
    if (!loadImage(image, len, id, reason)) return false;
    if (loaded) *loaded = true;
    return true;
  }
  /* AN EXTERNAL OF ITS OWN: its card names its alone (§407), refused before anything is written; loaded if it
   * is (replaced), or if a place is free or can be freed; stored in any case. */
  if ((reason = clash(id, role, names)).length()) return false;
  /* THE SD FIRST (§529), whoever sends it and wherever they aimed: a card with an SD keeps its externals there and
   * storage holds none. Before its SD is read (the first seconds of a start), nobody can say what it holds: refused,
   * to be sent again — it is then that an app sent Plaits "missing" to storage, at each restart. */
  if (SdCard::externalsPending()) { reason = "la carte lit encore les externals de sa SD : reessayer"; return false; }
  if (SdCard::mounted()) {
    const Stored* y = shelved(id.c_str());
    if (y && y->sd && y->bytes == len && y->crc == crcOf(image, len)) {      // the same image: nothing written
      if (loaded) *loaded = slotOf(id.c_str()) != nullptr;
      return true;
    }
    if (const Slot* s = slotOf(id.c_str()); s && !releaseVoices(*s)) { reason = id + " : une cue le tient — l'arrêter d'abord"; return false; }
    uint8_t* body = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > len + 256 * 1024
                    ? (uint8_t*)heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
    if (!body) { reason = "mémoire : pas la place de garder " + id + " le temps de l'écrire sur la SD"; return false; }
    memcpy(body, image, len);
    uint32_t n = 0;
    if (!SdCard::requestWrite((String(SD_FOLDER) + "/" + id + ".external").c_str(), body, len, n, reason)) return false;
    if (job) *job = n;
    return true;                                      // indexed by sdChanged, loaded by the follow after it
  }
  if (!roomFor(len, id, reason)) return false;
  const bool was = slotOf(id.c_str()) != nullptr;
  // A generator no cue names is kept, not loaded (§515): the test lane loads it while it plays.
  const std::vector<String> want = wanted();
  const bool idle = isGenerator(decl.c_str()) && std::find(want.begin(), want.end(), id) == want.end();
  if (was || (!idle && makeRoom(want))) {
    if (!loadImage(image, len, id, reason)) return false;
    if (loaded) *loaded = true;
  }
  Stored* x = shelved(id.c_str());
  const String file = id + ".external";
  /* The same image storage already keeps: nothing written (§478). An app sends its reserve's again after every
   * restart of the card, before the card has declared it — 635 KB for Plaits, 5 to 9 s of flash each time. */
  const uint32_t crc = crcOf(image, len);
  const bool same = x && !x->sd && x->file == file && x->crc == crc && x->bytes == len && !x->refused.length();
  if (x && x->file.length() && x->file != file) Differe::supprimerFichier((String(FOLDER) + "/" + x->file).c_str());
  {
    PsramSmallAllocs ps;   // the entry's Strings in PSRAM (§478)
    if (!x) { shelf.push_back(Stored()); x = &shelf.back(); x->id = id; }
    x->file = file;
  }
  x->role = role;
  x->declared = psramCopy(decl);
  x->names = psramCopy(names);
  x->crc = crc;
  x->bytes = len;
  x->sd = false;                              // a card lost since: storage's, until it is back
  x->refused = x->failed = x->other = String();
  const bool kept = same || Differe::poserFichierCopie(storedPath(id.c_str()).c_str(), (const char*)image, len);
  if (Slot* s = slotOf(id.c_str())) s->stored = kept;
  if (!kept) NIDMI_WEB_LOG("[externals] %s pas rangé : file d'écriture pleine", id.c_str());
  return true;
}

bool remove(const char* id, String& reason, uint32_t* job) {
  Guard g;
  if (job) *job = 0;
  Slot* s = slotOf(id);
  const Stored* kept = shelved(id);
  const bool onSd = kept && kept->sd;
  if (onSd && (!s || !s->builtin)) {
    if (s && !releaseVoices(*s)) { reason = String(id) + " : une cue le tient — l'arrêter d'abord"; return false; }
    uint32_t n = 0;
    if (!SdCard::requestRemove((String(SD_FOLDER) + "/" + kept->file).c_str(), n, reason)) return false;
    if (job) *job = n;
    return true;                                      // forgotten by sdChanged
  }
  if (!s) {
    // Not loaded: a stored image, deleted all the same.
    size_t size = 0;
    if (shelved(id) || (fileId(id) && StorageIndex::fileSize(storedPath(id).c_str(), size))) {
      forgetLocked(id);
      return true;
    }
    reason = String("aucun external chargé ni rangé pour ") + id;
    return false;
  }
  if (s->builtin) {
    if (standingOf(*s)) { reason = String(id) + " chargé joue : l'éteindre d'abord"; return false; }
  } else if (!releaseVoices(*s)) {
    reason = String(id) + " : une cue le tient — l'arrêter d'abord";
    return false;
  }
  const bool own = !s->builtin;
  s->ready = false;
  __sync_synchronize();
  vTaskDelay(pdMS_TO_TICKS(20));
  release(*s);
  if (own) forgetLocked(id);
  return true;
}

void forget(const char* id) {
  if (!fileId(id)) return;
  Guard g;
  forgetLocked(id);
}

bool onSd(const char* id) {
  Guard g;
  const Stored* x = shelved(id);
  return x && x->sd;
}

/* ── the test lane's place (§515) ── */
bool laneKnows(const char* id) {
  if (xSemaphoreTake(lock(), pdMS_TO_TICKS(20)) != pdTRUE) return true;   // busy loading: the job will say
  const Stored* x = shelved(id);
  const bool yes = x && !x->refused.length();
  xSemaphoreGive(lock());
  return yes;
}
const Module* laneModule() { return &laneSlots[0].loaded; }
bool laneLoaded(const char* id) { return laneSlots[0].data && (!id || !strcmp(laneSlots[0].loaded.id, id)); }
const Module* laneLoad(const char* id, String& reason) {
  constexpr size_t MARGIN = 256 * 1024;   // a loaded card must still be able to say who it is
  Guard g;
  const Stored* x = shelved(id);
  if (!x || x->refused.length()) {
    reason = x ? x->refused : String(id) + " n'est pas sur la carte — l'y envoyer (/externals)";
    return nullptr;
  }
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < 2 * x->bytes + MARGIN) {   // the file, then its image
    reason = String("PSRAM : pas la place de charger ") + id;
    return nullptr;
  }
  std::shared_ptr<char> image;
  size_t n = 0;
  String got;
  if (!readStored(*x, image, n, reason) || !loadImage((const uint8_t*)image.get(), n, got, reason, &laneSlots[0])) return nullptr;
  return laneModule();
}
void laneRelease() {
  Guard g;
  if (laneSlots[0].data) release(laneSlots[0]);
}

void begin(bool restoreStored) {
  lock();
  if (!restoreStored) {
    restoreSkipped = true;
    NIDMI_WEB_LOG("[externals] externals rangés NON chargés au démarrage : plantages de suite");
  }
  StorageIndex::run(boot, false);
}

void follow() {
  StorageIndex::run(followJob, true);
}

uint32_t prepare() {
  const uint32_t seq = ++requested;
  if (!__atomic_exchange_n(&followQueued, true, __ATOMIC_SEQ_CST)) StorageIndex::run(followJob, false);
  return seq;
}

uint32_t wantLive(uint8_t kind, const String& params) {
  if (kind > 1) return 0;
  /* An id neither the firmware carries nor the card stores waits for nothing: answered now, refused and named.
   * The index is under the Guard, which a load holds for a while: asked without waiting long — busy, the chain
   * waits as for any external, and the loop says the refusal. */
  if (xSemaphoreTake(lock(), pdMS_TO_TICKS(20)) == pdTRUE) {
    std::vector<String> ids;
    idsOf(params, ids, false);
    bool unknown = false;
    for (const String& id : ids) {
      uint8_t bi = 0;
      if (builtinOf(id.c_str(), bi)) continue;
      const Stored* x = shelved(id.c_str());
      if (!x || x->refused.length()) { unknown = true; break; }
    }
    xSemaphoreGive(lock());
    if (unknown) return 0;
  }
  int idx[3];
  Cues::preparedIndices(idx);
  xSemaphoreTake(liveMutex(), portMAX_DELAY);
  liveWish[kind] = params;
  liveCue[kind]  = idx[0];
  xSemaphoreGive(liveMutex());
  return readyFor(params, 0) ? 0 : prepare();
}

bool readyFor(const String& params, uint32_t seq) {
  if (seq && (int32_t)(served - seq) >= 0) return true;   // the follow that served it is done, loaded or not (0: ask only)
  std::vector<String> ids;
  idsOf(params, ids, false);
  for (const String& id : ids) {
    uint8_t bi = 0;
    if (builtinOf(id.c_str(), bi)) continue;
    bool there = false;
    portENTER_CRITICAL(&loadedMux);
    for (const Id& x : loadedIds) if (!strcmp(x.s, id.c_str())) { there = true; break; }
    portEXIT_CRITICAL(&loadedMux);
    if (!there) return false;
  }
  return true;
}

void retryTick(uint32_t nowMs) {
  static uint32_t last = 0;
  if (!waiting || nowMs - last < 1000) return;
  last = nowMs;
  StorageIndex::run(followJob, false);
}

bool use(const char* id, bool on, String& reason) {
  Guard g;
  Slot* s = slotOf(id);
  if (!s || !s->builtin) { reason = String("aucun remplaçant chargé pour ") + id; return false; }
  __sync_synchronize();
  standingOf(*s) = on ? &s->loaded : nullptr;
  return true;
}

String compare(const char* id, uint16_t rounds) {
  Slot* s = slotOf(id);
  if (!s || !s->builtin) return "{\"error\":\"aucun remplaçant chargé\"}";
  const Module* builtin = s->builtin;
  constexpr int N = 128;
  const Module* ms[2] = {builtin, &s->loaded};
  void* raw[2] = {};
  void* hd[2] = {};
  float* buf = (float*)heap_caps_malloc(6 * N * sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!buf) return "{\"error\":\"mémoire interne\"}";
  float* in[2] = {buf, buf + N};
  float* out[2][2] = {{buf + 2 * N, buf + 3 * N}, {buf + 4 * N, buf + 5 * N}};
  const bool inst = builtin->role == INST_ROLE;
  const int outs = inst ? builtin->outputs : 2;
  bool ok = true;
  for (int k = 0; k < 2 && ok; k++) {
    raw[k] = heap_caps_malloc(builtin->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    hd[k] = raw[k] ? ms[k]->create(raw[k], 44100, *ms[k]) : nullptr;
    ok = hd[k] != nullptr;
    if (ok && inst) ms[k]->note(hd[k], 220.0f, 1.0f, 0.5f);
  }
  String j;
  if (ok) {
    uint32_t mn[2] = {UINT32_MAX, UINT32_MAX};
    uint64_t sum[2] = {0, 0};
    float diff = 0.0f;
    float ph = 0.0f;
    for (uint16_t r = 0; r < rounds; r++) {
      for (int i = 0; i < N; i++) {             // an effect's input: a sawtooth at 110 Hz, the same for both
        ph += 110.0f / 44100.0f; ph -= ph >= 1.0f;
        in[0][i] = in[1][i] = 0.5f * (2.0f * ph - 1.0f);
      }
      for (int t = 0; t < 2; t++) {
        const int k = (r + t) & 1;              // each goes first one round in two
        const uint32_t c0 = esp_cpu_get_cycle_count();
        ms[k]->compute(hd[k], N, in, out[k]);
        const uint32_t c = esp_cpu_get_cycle_count() - c0;
        mn[k] = std::min(mn[k], c);
        sum[k] += c;
      }
      for (int o = 0; o < outs; o++)
        for (int i = 0; i < N; i++) diff = std::max(diff, fabsf(out[0][o][i] - out[1][o][i]));
    }
    j = String("{\"id\":\"") + id + "\",\"rounds\":" + rounds + ",\"frames\":" + N +
        ",\"builtin\":{\"min\":" + String((float)mn[0] / N, 1) + ",\"mean\":" + String((double)sum[0] / rounds / N, 1) + "}" +
        ",\"external\":{\"min\":" + String((float)mn[1] / N, 1) + ",\"mean\":" + String((double)sum[1] / rounds / N, 1) + "}" +
        ",\"max_difference\":" + String(diff, 9) + "}";
  } else {
    j = "{\"error\":\"PSRAM pour les essais\"}";
  }
  for (int k = 0; k < 2; k++) if (raw[k]) heap_caps_free(raw[k]);
  heap_caps_free(buf);
  return j;
}

String offer() {
  String j = "{\"format\":3,\"abi\":" + String(Imports::ABI) + ",\"places\":" + String(EXTERNALS_MAX) + ",\"imports\":[";
  for (uint16_t i = 0; i < Imports::count(); i++) j += String(i ? ",\"" : "\"") + Imports::at(i).name + "\"";
  return j + "]}";
}

String status() {
  Guard g;
  String j = offer();
  j.remove(j.length() - 1);                  // its "}": the rest follows
  // Where they live (§529): its SD, or storage without one; `reading`: its SD not indexed yet, what follows is not all.
  j += String(",\"home\":\"") + (SdCard::mounted() ? "sd" : "storage") + "\",\"reading\":" + (SdCard::externalsPending() ? "true" : "false");
  j += ",\"externals\":[";
  bool first = true;
  for (const Slot& s : slots) {
    if (!s.data) continue;
    j += first ? "{" : ",{";
    first = false;
    j += "\"id\":\"" + String(s.loaded.id) + "\",\"role\":\"" + (s.loaded.role == INST_ROLE ? "inst" : "fx") + "\"";
    if (s.builtin) j += ",\"stands_in\":true,\"playing\":" + String(standingOf(s) ? "true" : "false");
    else           j += ",\"stands_in\":false,\"kind\":" + String(kindOf(s));
    j += ",\"data\":\"0x" + String((uint32_t)s.data, HEX) + "\",\"exec\":\"0x" + String((uint32_t)s.exec, HEX) + "\"";
    j += ",\"size\":" + String(s.size) + ",\"code\":" + String(s.text) + ",\"relocs\":" + String(s.relocs) +
         ",\"imports\":" + String(s.imports) + ",\"load_us\":" + String((long)s.loadUs) +
         ",\"psram_taken\":" + String((unsigned)s.psramTaken) + ",\"state_bytes\":" + String(s.loaded.bytes) +
         ",\"stored\":" + (s.stored ? "true" : "false") + "}";
  }
  j += "],\"stored\":[";
  first = true;
  for (const Stored& x : shelf) {
    j += first ? "{" : ",{";
    first = false;
    j += "\"file\":\"" + x.file + "\",\"id\":\"" + x.id + "\",\"role\":\"" + (x.role == INST_ROLE ? "inst" : "fx") +
         "\",\"loaded\":" + (slotOf(x.id.c_str()) ? "true" : "false");
    if (x.crc)                  j += ",\"crc\":\"" + hex8(x.crc) + "\"";
    j += ",\"bytes\":" + String((unsigned)x.bytes) + ",\"where\":\"" + (x.sd ? "sd" : "storage") + "\"";
    if (x.refused.length())     j += ",\"refused\":\"" + x.refused + "\"";
    else if (x.failed.length()) j += ",\"failed\":\"" + x.failed + "\"";
    if (x.other.length())       j += ",\"other\":\"" + x.other + "\"";
    j += "}";
  }
  j += "],\"lane\":" + (laneSlots[0].data ? "\"" + String(laneSlots[0].loaded.id) + "\"" : String("null")) + ",\"named\":[";
  first = true;
  for (const String& id : named()) { j += (first ? "\"" : ",\"") + id + "\""; first = false; }
  j += "],\"wanted\":[";   // the cue that plays, the armed one, a jump's target (§431)
  first = true;
  for (const String& id : wanted()) { j += (first ? "\"" : ",\"") + id + "\""; first = false; }
  j += "],\"boot\":" + (restoreSkipped ? String("\"skipped\"") : "[" + restored + "]");
  j += ",\"psram_free\":" + String((unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) + "}";
  return j;
}

}  // namespace External
}  // namespace Modules
