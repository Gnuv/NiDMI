/* Modules loaded apart from the firmware (MESURES §395-396): see External.h. */
#include "External.h"
#include "Imports.h"
#include <esp_heap_caps.h>
#include <esp_mmu_map.h>
#include <esp_cache.h>
#include <esp_timer.h>
#include <esp_cpu.h>
#include <string.h>
#include <math.h>
#include <algorithm>

namespace Modules {
namespace External {
namespace {

/* The image's head, written by scripts/modules/extmod/pack.py. */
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

/* The module's header (module_image.cpp). */
struct ImageHeader {
  uint32_t  magic, version, bytes;
  CreateFn  create;
  ComputeFn compute;
  ClearFn   clear;
  SetFn     set;
  NoteFn    note;
  ReadFn    read;
};

struct Slot {
  uint8_t*      data = nullptr;   // the image, through the data bus
  uint8_t*      exec = nullptr;   // the same bytes, through the instruction bus
  uint32_t      size = 0, text = 0, relocs = 0, imports = 0;
  const Module* builtin = nullptr;
  uint8_t       index = 0;        // in Modules::INST or Modules::FX
  Module        loaded;
  int64_t       loadUs = 0;
  size_t        psramTaken = 0;
};
Slot slots[SLOTS];
const Module* volatile standingInst[INST_COUNT > 0 ? INST_COUNT : 1] = {};
const Module* volatile standingFx[FX_COUNT > 0 ? FX_COUNT : 1] = {};

const Module* volatile& standingOf(const Slot& s) {
  return s.builtin->role == INST_ROLE ? standingInst[s.index] : standingFx[s.index];
}
/* The built-in module `id`, an instrument or an effect. */
const Module* builtinOf(const char* id, uint8_t& index) {
  if (const Module* m = findInst(id, &index)) return m;
  return find(id, &index);
}
Slot* slotOf(const Module* builtin) {
  for (Slot& s : slots) if (s.data && s.builtin == builtin) return &s;
  return nullptr;
}
void release(Slot& s) {
  if (s.data) heap_caps_free(s.data);
  s = Slot();
}

}  // namespace

const Module* insteadInst(uint8_t index) { return index < INST_COUNT ? standingInst[index] : nullptr; }
const Module* insteadFx(uint8_t index) { return index < FX_COUNT ? standingFx[index] : nullptr; }

bool load(const uint8_t* image, size_t len, const char* id, String& reason) {
  Head h;
  if (len < sizeof h) { reason = "image trop courte"; return false; }
  memcpy(&h, image, sizeof h);
  if (memcmp(h.magic, "NMIM", 4) || h.version != 2) { reason = "pas une image de module (format 2)"; return false; }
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
  uint8_t index = 0;
  const Module* builtin = builtinOf(id, index);
  if (!builtin) { reason = String("aucun module ") + id + " dans ce firmware"; return false; }
  Slot* s = slotOf(builtin);
  if (s && standingOf(*s)) { reason = String(id) + " chargé joue : l'éteindre d'abord"; return false; }
  if (!s) for (Slot& x : slots) if (!x.data) { s = &x; break; }
  if (!s) { reason = String(SLOTS) + " modules chargés au plus"; return false; }
  vTaskDelay(pdMS_TO_TICKS(20));   // a block the audio task may still be in has ended
  release(*s);

  const int64_t t0 = esp_timer_get_time();
  const size_t free0 = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  uint8_t* d = (uint8_t*)heap_caps_aligned_alloc(32, h.size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!d) { reason = String(h.size) + " o de PSRAM indisponibles"; return false; }
  memcpy(d, image + sizeof h, h.size);

  // The same PSRAM through the instruction bus.
  esp_paddr_t paddr = 0;
  mmu_target_t target;
  void* x = nullptr;
  esp_err_t e = esp_mmu_vaddr_to_paddr(d, &paddr, &target);
  if (e == ESP_OK) e = esp_mmu_paddr_to_vaddr(paddr, target, MMU_VADDR_INSTRUCTION, &x);
  if (e != ESP_OK || !x) {
    heap_caps_free(d);
    reason = String("pas d'alias d'instructions pour la PSRAM (") + esp_err_to_name(e) + ")";
    return false;
  }

  // Relocate: into the code by the code alias, into the data by the data alias, an import to the
  // firmware's own. Nothing else: an image holds no address of a firmware.
  const uint8_t* offs = image + sizeof h + h.size;
  for (uint32_t i = 0; i < h.relocs; i++) {
    uint32_t off, v;
    memcpy(&off, offs + 4 * i, 4);
    if (off + 4 > h.size) { heap_caps_free(d); reason = "relocation hors de l'image"; return false; }
    memcpy(&v, d + off, 4);
    if (v >= h.base && v < h.base + h.text)      v = v - h.base + (uint32_t)x;
    else if (v >= h.base && v <= h.base + h.size) v = v - h.base + (uint32_t)d;   // <=: one past an array's end
    else if (v >= IMPORT_BASE && v < IMPORT_BASE + IMPORT_STEP * h.imports) {
      const uint32_t k = (v - IMPORT_BASE) / IMPORT_STEP;
      v = (uint32_t)bound[k] + (v - IMPORT_BASE - IMPORT_STEP * k);
    } else {
      heap_caps_free(d);
      reason = String("adresse absolue 0x") + String(v, HEX) + " ni dans l'image ni importée";
      return false;
    }
    memcpy(d + off, &v, 4);
  }
  // Written through the data cache: to the PSRAM, then the instruction cache forgets the page.
  esp_cache_msync(d, h.size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA |
                             ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  esp_cache_msync(x, h.size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST |
                             ESP_CACHE_MSYNC_FLAG_UNALIGNED);

  ImageHeader ih;
  memcpy(&ih, d + h.header, sizeof ih);
  if (ih.magic != 0x444F4D4E || ih.version != 2 || ih.bytes != builtin->bytes) {
    heap_caps_free(d);
    reason = String("en-tête du module refusé (") + ih.bytes + " o d'état, l'intégré " + builtin->bytes + ")";
    return false;
  }
  s->builtin = builtin;
  s->index = index;
  s->loaded = *builtin;            // its parameters, voices, role, bus: the built-in's
  s->loaded.create  = ih.create;
  s->loaded.compute = ih.compute;
  s->loaded.clear   = ih.clear;
  s->loaded.set     = ih.set;
  s->loaded.note    = builtin->role == INST_ROLE ? ih.note : nullptr;
  s->loaded.read    = builtin->busCount ? ih.read : nullptr;
  s->data = d; s->exec = (uint8_t*)x; s->size = h.size; s->text = h.text; s->relocs = h.relocs;
  s->imports = h.imports;
  s->loadUs = esp_timer_get_time() - t0;
  s->psramTaken = free0 - heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  return true;
}

bool use(const char* id, bool on, String& reason) {
  uint8_t index = 0;
  const Module* builtin = builtinOf(id, index);
  Slot* s = builtin ? slotOf(builtin) : nullptr;
  if (!s) { reason = String("aucun module chargé pour ") + id; return false; }
  __sync_synchronize();
  standingOf(*s) = on ? &s->loaded : nullptr;
  return true;
}

String compare(const char* id, uint16_t rounds) {
  uint8_t index = 0;
  const Module* builtin = builtinOf(id, index);
  Slot* s = builtin ? slotOf(builtin) : nullptr;
  if (!s) return "{\"error\":\"aucun module chargé\"}";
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
        ",\"loaded\":{\"min\":" + String((float)mn[1] / N, 1) + ",\"mean\":" + String((double)sum[1] / rounds / N, 1) + "}" +
        ",\"max_difference\":" + String(diff, 9) + "}";
  } else {
    j = "{\"error\":\"PSRAM pour les essais\"}";
  }
  for (int k = 0; k < 2; k++) if (raw[k]) heap_caps_free(raw[k]);
  heap_caps_free(buf);
  return j;
}

String status() {
  String j = "{\"abi\":" + String(Imports::ABI) + ",\"imports\":[";
  for (uint16_t i = 0; i < Imports::count(); i++) j += String(i ? ",\"" : "\"") + Imports::at(i).name + "\"";
  j += "],\"loaded\":[";
  bool first = true;
  for (const Slot& s : slots) {
    if (!s.data) continue;
    j += first ? "{" : ",{";
    first = false;
    j += "\"id\":\"" + String(s.builtin->id) + "\",\"role\":\"" + (s.builtin->role == INST_ROLE ? "inst" : "fx") + "\"";
    j += ",\"playing\":" + String(standingOf(s) ? "true" : "false");
    j += ",\"data\":\"0x" + String((uint32_t)s.data, HEX) + "\",\"exec\":\"0x" + String((uint32_t)s.exec, HEX) + "\"";
    j += ",\"size\":" + String(s.size) + ",\"code\":" + String(s.text) + ",\"relocs\":" + String(s.relocs) +
         ",\"imports\":" + String(s.imports) + ",\"load_us\":" + String((long)s.loadUs) +
         ",\"psram_taken\":" + String((unsigned)s.psramTaken) + ",\"state_bytes\":" + String(s.builtin->bytes) + "}";
  }
  j += "],\"psram_free\":" + String((unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) + "}";
  return j;
}

}  // namespace External
}  // namespace Modules
