/* The registry's lookups (MESURES §284) — the data is generated (Modules.gen.cpp); the places
 * after it hold the externals (§397, External.h). */
#include "Module.h"
#include "External.h"
#include <string.h>

namespace Modules {

extern const char* const IDS;
extern const char* const INST_IDS;
extern const char* const JSON;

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
const char* instIds() { return INST_IDS; }
const char* ids() { return IDS; }

}  // namespace Modules
