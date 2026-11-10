#pragma once
/* THE MODULE CONTRACT (MESURES §284, CONSTRUCTEUR_FIRMWARE.md in the app repository).
 *
 * A module is a FOLDER, src/audio/modules/<id>/: its module.json (what it is: its parameters,
 * its CC prefix, its faceplate, its provenance), its source (a Faust .dsp) and the C++ drawn
 * from it. Nothing in the firmware names a module: the build GENERATES the registry
 * (scripts/modules/generate-registry.py -> Modules.gen.h / Modules.gen.cpp) from the folders a
 * recipe keeps — a module left out is not even compiled. The card declares what it carries
 * (GET /api/audio/modules) and the app draws its menus, faceplates and cue keys from it.
 *
 * What the audio path sees of a module — an effect, stereo in, stereo out:
 *   create(mem, rate, self)  build it in `bytes` of PSRAM the card gives (a writer, never the
 *                            audio task); returns the handle, or null;
 *   compute(h, n, in, out)   n frames (at most 128), in[0..1] -> out[0..1], never in place;
 *                            no allocation, no lock, no I/O;
 *   clear(h)                 forget its state: the next block starts from silence;
 *   set(h, i, v)             parameter i (module.json order), already within its bounds.
 * A Faust class gets all four from FaustModule<T> (FaustModule.h): a Faust module has no C++
 * written by hand. */
#include <stdint.h>

namespace Modules {

struct Param {
  const char* id;       // "cutoff": the app's parameter, and after the prefix the card's name
  const char* name;     // "lp_cutoff": what a learnt CC, an automation, setParam name it
  const char* zone;     // the Faust slider's label ("cutoff"), null for a hand-written module
  float def, lo, hi;
  bool  octaves;        // a CC spreads it by octaves (module.json "scale": "log")
};

struct Module;
typedef void* (*CreateFn)(void* mem, int sampleRate, const Module& self);
typedef void  (*ComputeFn)(void* h, int frames, float** in, float** out);
typedef void  (*ClearFn)(void* h);
typedef void  (*SetFn)(void* h, uint8_t i, float v);

struct Module {
  const char*  id;      // "low-pass", in dashes: the cue's key and the app's procFile
  const char*  prefix;  // "lp"
  const Param* params;
  uint8_t      paramCount;
  uint32_t     bytes;   // what create() needs, in PSRAM
  CreateFn     create;
  ComputeFn    compute;
  ClearFn      clear;
  SetFn        set;
};

}  // namespace Modules

#include "Modules.gen.h"

namespace Modules {

/* The effects this firmware carries, in the registry's order (generated). */
extern const Module* const FX[FX_COUNT > 0 ? FX_COUNT : 1];

/* The module of that id, or null — and its index. */
const Module* find(const char* id, uint8_t* index = nullptr);
/* The module and parameter whose card name (prefix_id, "lp_cutoff") is `name`; false if none. */
bool findParam(const char* name, uint8_t& module, uint8_t& param);
/* What the card declares (GET /api/audio/modules): every module's module.json, as generated. */
const char* json();
/* The ids, comma-separated ("low-pass,ambience"): what a refusal says a cue may hold. */
const char* ids();

}  // namespace Modules
