/* Externals: externals from the firmware (MESURES §395-397): see External.h. */
#include "External.h"
#include "Imports.h"
#include "../Instruments.h"
#include "../Effects.h"
#include "../ProcessCosts.h"
#include "../../config/EcrituresDifferees.h"
#include "../../config/StorageIndex.h"
#include "../../server/WebDebugConsole.h"
#include <LittleFS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>
#include <esp_mmu_map.h>
#include <esp_cache.h>
#include <esp_timer.h>
#include <esp_cpu.h>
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
  uint16_t version;        // of this format: 2
  uint16_t abi;            // Imports::ABI it was built for
  uint32_t base;           // the address it was linked at
  uint32_t text;           // its code's size: where its data starts
  uint32_t size;           // its whole size (its .bss: zeros)
  uint32_t relocs;         // words to relocate (their offsets follow the image)
  uint32_t header;         // the offset of the module's header
  uint32_t imports;        // names it calls (NUL-terminated, after the offsets)
};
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
};
Slot slots[EXTERNALS_MAX];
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
/* What the boot's restoring did, for status(): a JSON array's items. */
String restored;
bool   restoreSkipped = false;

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
void release(Slot& s) {
  s.ready = false;
  __sync_synchronize();
  if (s.data) heap_caps_free(s.data);
  s = Slot();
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

String declared(Role role) {
  String j;
  for (const Slot& s : slots)
    if (s.ready && s.loaded.role == role && s.declared) {
      if (j.length()) j += ",";
      j += s.declared;
    }
  return j;
}

namespace {

bool loadImage(const uint8_t* image, size_t len, String& id, String& reason) {
  Head h;
  if (len < sizeof h) { reason = "image trop courte"; return false; }
  memcpy(&h, image, sizeof h);
  if (memcmp(h.magic, "NMIM", 4) || h.version != 2) { reason = "pas un external (format 2)"; return false; }
  if (h.abi != Imports::ABI) {
    reason = String("image de l'ABI ") + h.abi + ", ce firmware offre l'ABI " + Imports::ABI;
    return false;
  }
  const size_t namesAt = sizeof h + (size_t)h.size + (size_t)h.relocs * 4;
  if (h.text > h.size || h.header + sizeof(ImageHeader) > h.size || namesAt > len || h.imports > IMPORTS_MAX) {
    reason = "image incohérente";
    return false;
  }
  // Its imports, bound by name before anything is allocated: a missing one refuses the image.
  const void* bound[IMPORTS_MAX];
  const char* name = (const char*)image + namesAt;
  const char* end = (const char*)image + len;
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
  const Module* builtin = builtinOf(m.id, index);
  Slot* s = slotOf(m.id);
  if (builtin) {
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
  if (!builtin) {
    const uint8_t kind = kindOf(*s) - 1;
    ProcessCosts::forget(m.role == INST_ROLE ? ProcessCosts::INST + kind : ProcessCosts::FX + kind);
    __sync_synchronize();
    s->ready = true;
  }
  return true;
}

}  // namespace

bool load(const uint8_t* image, size_t len, String& id, String& reason) {
  Guard g;
  if (!loadImage(image, len, id, reason)) return false;
  Slot* s = slotOf(id.c_str());
  if (s && !s->builtin) {
    // Kept for the next boots, written at the silence (§157): an upload is prepared, not played.
    s->stored = Differe::poserFichierCopie(storedPath(s->loaded.id).c_str(), (const char*)image, len);
    if (!s->stored) NIDMI_WEB_LOG("[externals] %s chargé mais pas rangé : file d'écriture pleine", s->loaded.id);
  }
  return true;
}

bool remove(const char* id, String& reason) {
  Guard g;
  Slot* s = slotOf(id);
  if (!s) {
    // Not loaded: a stored image the boot refused, deleted all the same.
    size_t size = 0;
    if (fileId(id) && StorageIndex::fileSize(storedPath(id).c_str(), size)) { forget(id); return true; }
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
  if (own) forget(id);
  return true;
}

void forget(const char* id) {
  if (!fileId(id)) return;
  const String path = storedPath(id);
  std::shared_ptr<char> t;
  size_t n = 0, size = 0;
  bool deleted = false;
  const bool held = Differe::attente(path.c_str(), t, n, deleted) ? !deleted : StorageIndex::fileSize(path.c_str(), size);
  if (held) Differe::supprimerFichier(path.c_str());
}

namespace {
/* THE BOOT: the images storage keeps, loaded again — in the storage task, on core 0 (§242). */
void restore() {
  File d = LittleFS.open(FOLDER);
  if (!d || !d.isDirectory()) return;
  std::vector<String> files;
  for (File f = d.openNextFile(); f; f = d.openNextFile())
    if (!f.isDirectory() && String(f.name()).endsWith(".external")) files.push_back(String(FOLDER) + "/" + f.name());
  d.close();
  for (const String& path : files) {
    std::shared_ptr<char> image;
    size_t n = 0;
    String id, reason;
    const String file = path.substring(path.lastIndexOf('/') + 1);
    bool ok = Differe::lire(path.c_str(), image, n);
    if (!ok) reason = "illisible";
    {
      Guard g;
      ok = ok && loadImage((const uint8_t*)image.get(), n, id, reason);
      Slot* s = ok ? slotOf(id.c_str()) : nullptr;
      if (s && s->builtin) {
        // The firmware carries it now: a stand-in nobody switched on is no use. The file stays.
        s->ready = false;
        vTaskDelay(pdMS_TO_TICKS(20));
        release(*s);
        ok = false;
        reason = "le firmware porte désormais " + id;
      } else if (s) {
        s->stored = true;
        if (file != id + ".external") NIDMI_WEB_LOG("[externals] %s porte l'external %s", file.c_str(), id.c_str());
      }
    }
    if (restored.length()) restored += ",";
    restored += "{\"file\":\"" + file + "\"" +
                (ok ? ",\"loaded\":\"" + id + "\"" : ",\"error\":\"" + reason + "\"") + "}";
    if (ok) NIDMI_WEB_LOG("[externals] %s chargé depuis storage", id.c_str());
    else    NIDMI_WEB_LOG("[externals] %s refusé au démarrage : %s", file.c_str(), reason.c_str());
  }
}
}  // namespace

void begin(bool restoreStored) {
  lock();
  if (!restoreStored) {
    restoreSkipped = true;
    NIDMI_WEB_LOG("[externals] externals rangés NON rechargés : plantages de suite au démarrage");
    return;
  }
  StorageIndex::run(restore, false);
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

String status() {
  String j = "{\"abi\":" + String(Imports::ABI) + ",\"places\":" + String(EXTERNALS_MAX) + ",\"imports\":[";
  for (uint16_t i = 0; i < Imports::count(); i++) j += String(i ? ",\"" : "\"") + Imports::at(i).name + "\"";
  j += "],\"externals\":[";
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
  j += "],\"boot\":" + (restoreSkipped ? String("\"skipped\"") : "[" + restored + "]");
  j += ",\"psram_free\":" + String((unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) + "}";
  return j;
}

}  // namespace External
}  // namespace Modules
