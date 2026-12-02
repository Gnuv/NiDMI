/* The registry's lookups (MESURES §284) — the data is generated (Modules.gen.cpp). */
#include "Module.h"
#include <string.h>

namespace Modules {

extern const char* const IDS;
extern const char* const INST_IDS;
extern const char* const JSON;

const Module* find(const char* id, uint8_t* index) {
  if (!id) return nullptr;
  for (uint8_t i = 0; i < FX_COUNT; i++)
    if (!strcmp(FX[i]->id, id)) {
      if (index) *index = i;
      return FX[i];
    }
  return nullptr;
}

bool findParam(const char* name, uint8_t& module, uint8_t& param) {
  if (!name) return false;
  for (uint8_t i = 0; i < FX_COUNT; i++)
    for (uint8_t k = 0; k < FX[i]->paramCount; k++)
      if (!strcmp(FX[i]->params[k].name, name)) { module = i; param = k; return true; }
  return false;
}

const Module* findInst(const char* id, uint8_t* index) {
  if (!id) return nullptr;
  for (uint8_t i = 0; i < INST_COUNT; i++)
    if (!strcmp(INST[i]->id, id)) {
      if (index) *index = i;
      return INST[i];
    }
  return nullptr;
}

bool findInstParam(const char* name, uint8_t& module, uint8_t& param) {
  if (!name) return false;
  for (uint8_t i = 0; i < INST_COUNT; i++)
    for (uint8_t k = 0; k < INST[i]->paramCount; k++)
      if (!strcmp(INST[i]->params[k].name, name)) { module = i; param = k; return true; }
  return false;
}

const char* json() { return JSON; }
const char* instIds() { return INST_IDS; }
const char* ids() { return IDS; }

}  // namespace Modules
