/* The registry's lookups (MESURES §284) — the data is generated (Modules.gen.cpp); the places
 * after it hold the externals (§397, External.h). */
#include "Module.h"
#include "External.h"
#include <string.h>
#include <esp_rom_crc.h>
#include <esp_heap_caps.h>
#include <miniz.h>
#if __has_include("../../nidmi_fw_version.h")
#  include "../../nidmi_fw_version.h"
#endif
#ifndef NIDMI_FW_VERSION
#  define NIDMI_FW_VERSION ""
#endif

namespace Modules {

extern const char* const IDS;
extern const char* const INST_IDS;
extern const unsigned JSON_SIZE, JSON_Z_SIZE;
extern const unsigned char JSON_Z[];

/* What the modules declare, as text: deflated in the image (31 KB less in each slot, MESURES §513), inflated once,
 * at the first question, by the ROM's own code — into PSRAM, where it stays. Its decompressor (11 KB) does
 * not fit the web server's stack. */
static const char* inflated() {
  tinfl_decompressor* d = (tinfl_decompressor*)heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM);
  char* text = (char*)heap_caps_malloc(JSON_SIZE + 1, MALLOC_CAP_SPIRAM);
  size_t in = JSON_Z_SIZE, out = JSON_SIZE;
  bool ok = d && text;
  if (ok) {
    tinfl_init(d);
    ok = tinfl_decompress(d, JSON_Z, &in, (mz_uint8*)text, (mz_uint8*)text, &out,
                          TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) == TINFL_STATUS_DONE
         && out == JSON_SIZE;
  }
  heap_caps_free(d);
  if (ok) { text[out] = 0; return text; }
  heap_caps_free(text);
  return "{\"version\":1,\"fx\":[],\"inst\":[]}";
}
static const char* text() { static const char* const t = inflated(); return t; }

const Module* fxAt(uint8_t kind) {
  if (kind < FX_COUNT) {
    const Module* standing = External::insteadFx(kind);
    return standing ? standing : FX[kind];
  }
  return kind < FX_KINDS ? External::externalAt(FX_ROLE, kind - FX_COUNT) : nullptr;
}

const Module* instAt(uint8_t kind) {
  if (kind < INST_COUNT) {
    const Module* standing = External::insteadInst(kind);
    return standing ? standing : INST[kind];
  }
  return kind < INST_KINDS ? External::externalAt(INST_ROLE, kind - INST_COUNT) : nullptr;
}

const Module* find(const char* id, uint8_t* index) {
  if (!id) return nullptr;
  for (uint8_t i = 0; i < FX_KINDS; i++)
    if (const Module* m = fxAt(i))
      if (!strcmp(m->id, id)) {
        if (index) *index = i;
        return m;
      }
  return nullptr;
}

bool findParam(const char* name, uint8_t& module, uint8_t& param) {
  if (!name) return false;
  for (uint8_t i = 0; i < FX_KINDS; i++)
    if (const Module* m = fxAt(i))
      for (uint8_t k = 0; k < m->paramCount; k++)
        if (!strcmp(m->params[k].name, name)) { module = i; param = k; return true; }
  return false;
}

const Module* findInst(const char* id, uint8_t* index) {
  if (!id) return nullptr;
  for (uint8_t i = 0; i < INST_KINDS; i++)
    if (const Module* m = instAt(i))
      if (!strcmp(m->id, id)) {
        if (index) *index = i;
        return m;
      }
  return nullptr;
}

bool findInstParam(const char* name, uint8_t& module, uint8_t& param) {
  if (!name) return false;
  for (uint8_t i = 0; i < INST_KINDS; i++)
    if (const Module* m = instAt(i))
      for (uint8_t k = 0; k < m->paramCount; k++)
        if (!strcmp(m->params[k].name, name)) { module = i; param = k; return true; }
  return false;
}

/* The generated text is {"version":1,"fx":[…],"inst":[…]}: the externals go at the end of each, and
 * what an external must be to load here closes it ("externals", §405). */
static String withExternals() {
  const String fx = External::declared(FX_ROLE), inst = External::declared(INST_ROLE);
  const char* const JSON = text();
  if (!fx.length() && !inst.length()) return String(JSON);
  const char* a = strstr(JSON, "],\"inst\":[");
  const size_t len = strlen(JSON);
  if (!a || len < 2) return String(JSON);
  String j;
  j.reserve(len + fx.length() + inst.length() + 4);
  const size_t fxEnd = a - JSON;                          // at the "]" closing the effects
  j.concat(JSON, fxEnd);
  if (fx.length()) { if (JSON[fxEnd - 1] != '[') j += ","; j += fx; }
  const char* instStart = a + 10;                         // after "],\"inst\":["
  j += "],\"inst\":[";
  const size_t instLen = len - 2 - (instStart - JSON);    // up to the final "]}"
  j.concat(instStart, instLen);
  if (inst.length()) { if (instLen) j += ","; j += inst; }
  j += "]}";
  return j;
}

String json() {
  String j = withExternals();
  if (!j.endsWith("}")) return j;
  j.remove(j.length() - 1);
  return j + ",\"externals\":" + External::offer() + "}";
}
String signature() {
  static uint32_t own = 0;                                  // the firmware's part, constant
  if (!own) own = esp_rom_crc32_le(esp_rom_crc32_le(0, (const uint8_t*)NIDMI_FW_VERSION, strlen(NIDMI_FW_VERSION)),
                                   JSON_Z, JSON_Z_SIZE);
  uint32_t crc = External::declaredCrc(FX_ROLE, own);
  crc = External::declaredCrc(INST_ROLE, esp_rom_crc32_le(crc, (const uint8_t*)"|", 1));
  char tag[16];
  snprintf(tag, sizeof tag, "\"m%08lx\"", (unsigned long)crc);
  return tag;
}
const char* instIds() { return INST_IDS; }
const char* ids() { return IDS; }

void noteUnknown(const String& item, char* buf, uint32_t size) {
  const int colon = item.indexOf(':');
  const String id = colon < 0 ? item : item.substring(0, colon);
  const size_t have = strlen(buf);
  if (!id.length() || have + id.length() + 2 >= size) return;
  if (have) strlcat(buf, ",", size);
  strlcat(buf, id.c_str(), size);
}

String refusedSaid(const char* what, const char* unknown, uint8_t over, uint8_t perCue) {
  String r;
  if (unknown && unknown[0])
    r = String(what) + " écarté, ni dans le firmware ni chargé : " + unknown;
  if (over) {
    if (r.length()) r += " ; ";
    r += String(over) + " " + what + (over > 1 ? "s" : "") + " au-delà des " + perCue + " d'une cue";
  }
  return r;
}

}  // namespace Modules
