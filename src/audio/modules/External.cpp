/* A module loaded apart from the firmware (spike, MESURES §395): see External.h. */
#include "External.h"
#include <esp_heap_caps.h>
#include <esp_mmu_map.h>
#include <esp_cache.h>
#include <esp_timer.h>
#include <esp_cpu.h>
#include <string.h>
#include <algorithm>

namespace Modules {
namespace External {
namespace {

/* The image's head, written by scripts/modules/extmod/pack.py. */
struct Head {
  char     magic[4];       // "NMIM"
  uint32_t base;           // the address it was linked at
  uint32_t text;           // its code's size: where its data starts
  uint32_t size;           // its whole size (its .bss: zeros)
  uint32_t relocs;         // words to relocate (their offsets follow the image)
  uint32_t header;         // the offset of the module's header
};
/* The module's header (module_image.cpp). */
struct ImageHeader {
  uint32_t  magic, version, bytes;
  CreateFn  create;
  ComputeFn compute;
  ClearFn   clear;
  SetFn     set;
  NoteFn    note;
};

uint8_t*               data = nullptr;   // the image, through the data bus
uint8_t*               exec = nullptr;   // the same bytes, through the instruction bus
uint32_t               size = 0, text = 0, relocs = 0, moved = 0;
uint8_t                kind = 0xFF;      // the built-in it stands for (Modules::INST)
Module                 loaded;
const Module* volatile standing[INST_COUNT > 0 ? INST_COUNT : 1] = {};
int64_t                loadUs = 0;
size_t                 psramTaken = 0;
String                 lastError;

void unload() {
  if (data) heap_caps_free(data);
  data = exec = nullptr;
  size = text = relocs = moved = 0;
  kind = 0xFF;
}

}  // namespace

const Module* instead(uint8_t index) { return index < INST_COUNT ? standing[index] : nullptr; }

bool load(const uint8_t* image, size_t len, const char* id, String& reason) {
  Head h;
  if (len < sizeof h) { reason = "image trop courte"; return false; }
  memcpy(&h, image, sizeof h);
  if (memcmp(h.magic, "NMIM", 4) || h.text > h.size || h.header + sizeof(ImageHeader) > h.size ||
      sizeof h + (size_t)h.size + (size_t)h.relocs * 4 != len) {
    reason = "pas une image de module";
    return false;
  }
  uint8_t index = 0;
  const Module* builtin = findInst(id, &index);
  if (!builtin) { reason = String("aucun instrument ") + id + " dans ce firmware"; return false; }
  if (standing[index]) { reason = "le module chargé joue : l'éteindre d'abord"; return false; }
  for (uint8_t i = 0; i < INST_COUNT; i++)
    if (standing[i]) { reason = "un module chargé joue : l'éteindre d'abord"; return false; }
  vTaskDelay(pdMS_TO_TICKS(20));   // a block the audio task may still be in has ended
  unload();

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

  // Relocate: a pointer into the code by the code alias, into the data by the data alias.
  const uint8_t* offs = image + sizeof h + h.size;
  uint32_t n = 0;
  for (uint32_t i = 0; i < h.relocs; i++) {
    uint32_t off, v;
    memcpy(&off, offs + 4 * i, 4);
    if (off + 4 > h.size) { heap_caps_free(d); reason = "relocation hors de l'image"; return false; }
    memcpy(&v, d + off, 4);
    if (v >= h.base && v < h.base + h.text)      { v = v - h.base + (uint32_t)x; n++; }
    else if (v >= h.base && v < h.base + h.size) { v = v - h.base + (uint32_t)d; n++; }
    memcpy(d + off, &v, 4);
  }
  // Written through the data cache: to the PSRAM, then the instruction cache forgets the page.
  esp_cache_msync(d, h.size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA |
                             ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  esp_cache_msync(x, h.size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST |
                             ESP_CACHE_MSYNC_FLAG_UNALIGNED);

  ImageHeader ih;
  memcpy(&ih, d + h.header, sizeof ih);
  if (ih.magic != 0x444F4D4E || ih.bytes != builtin->bytes) {
    heap_caps_free(d);
    reason = String("en-tête du module refusé (") + ih.bytes + " o d'état, l'intégré " + builtin->bytes + ")";
    return false;
  }
  loaded = *builtin;               // its parameters, voices, role: the built-in's
  loaded.create  = ih.create;
  loaded.compute = ih.compute;
  loaded.clear   = ih.clear;
  loaded.set     = ih.set;
  loaded.note    = ih.note;
  data = d; exec = (uint8_t*)x; size = h.size; text = h.text; relocs = h.relocs; moved = n; kind = index;
  loadUs = esp_timer_get_time() - t0;
  psramTaken = free0 - heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  return true;
}

bool use(bool on, String& reason) {
  if (!data) { reason = "aucun module chargé"; return false; }
  __sync_synchronize();
  standing[kind] = on ? &loaded : nullptr;
  return true;
}

String compare(uint16_t rounds) {
  if (!data) return "{\"error\":\"aucun module chargé\"}";
  const Module* builtin = INST[kind];
  constexpr int N = 128;
  const Module* ms[2] = {builtin, &loaded};
  void* raw[2] = {};
  void* hd[2] = {};
  float* buf = (float*)heap_caps_malloc(4 * N * sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  String j;
  if (!buf) return "{\"error\":\"mémoire interne\"}";
  float* in[2] = {buf, buf + N};
  float* out[2] = {buf + 2 * N, buf + 3 * N};
  memset(buf, 0, 4 * N * sizeof(float));
  bool ok = true;
  for (int k = 0; k < 2 && ok; k++) {
    raw[k] = heap_caps_malloc(builtin->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    hd[k] = raw[k] ? ms[k]->create(raw[k], 44100, *ms[k]) : nullptr;
    ok = hd[k] != nullptr;
    if (ok) ms[k]->note(hd[k], 220.0f, 1.0f, 0.5f);
  }
  if (ok) {
    uint32_t mn[2] = {UINT32_MAX, UINT32_MAX};
    uint64_t sum[2] = {0, 0};
    float diff = 0.0f;
    for (uint16_t r = 0; r < rounds; r++)
      for (int k = 0; k < 2; k++) {       // interleaved: the same conditions for both
        const uint32_t c0 = esp_cpu_get_cycle_count();
        ms[k]->compute(hd[k], N, in, out);
        const uint32_t c = esp_cpu_get_cycle_count() - c0;
        mn[k] = std::min(mn[k], c);
        sum[k] += c;
        if (k == 0) memcpy(in[1], out[0], N * sizeof(float));   // keep the built-in's block
        else for (int i = 0; i < N; i++) diff = std::max(diff, fabsf(out[0][i] - in[1][i]));
      }
    j = String("{\"rounds\":") + rounds + ",\"frames\":" + N +
        ",\"builtin\":{\"min\":" + String((float)mn[0] / N, 1) + ",\"mean\":" + String((double)sum[0] / rounds / N, 1) + "}" +
        ",\"loaded\":{\"min\":" + String((float)mn[1] / N, 1) + ",\"mean\":" + String((double)sum[1] / rounds / N, 1) + "}" +
        ",\"max_difference\":" + String(diff, 9) + "}";
  } else {
    j = "{\"error\":\"PSRAM pour les voix d'essai\"}";
  }
  for (int k = 0; k < 2; k++) if (raw[k]) heap_caps_free(raw[k]);
  heap_caps_free(buf);
  return j;
}

String status() {
  String j = "{\"loaded\":";
  j += data ? "true" : "false";
  if (data) {
    j += ",\"id\":\"" + String(INST[kind]->id) + "\"";
    j += ",\"playing\":" + String(standing[kind] ? "true" : "false");
    j += ",\"data\":\"0x" + String((uint32_t)data, HEX) + "\",\"exec\":\"0x" + String((uint32_t)exec, HEX) + "\"";
    j += ",\"size\":" + String(size) + ",\"code\":" + String(text) + ",\"relocs\":" + String(relocs) +
         ",\"moved\":" + String(moved) + ",\"load_us\":" + String((long)loadUs) +
         ",\"psram_taken\":" + String((unsigned)psramTaken) + ",\"state_bytes\":" + String(INST[kind]->bytes);
  }
  j += ",\"psram_free\":" + String((unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) + "}";
  return j;
}

}  // namespace External
}  // namespace Modules
