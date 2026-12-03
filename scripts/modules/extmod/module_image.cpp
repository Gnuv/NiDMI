/* A MODULE BUILT APART FROM THE FIRMWARE (MESURES §395-397): the same FaustModule<T> the registry
 * compiles in, linked alone (build.sh) and loaded into PSRAM by src/audio/modules/External.cpp.
 * Its header is found by its offset in the image: its operations, its descriptor (descriptor.gen.h,
 * from its module.json) and the text the card declares. The loader relocates it like the rest. */
/* -O3, the regime of the registry that compiles the built-in (Modules.gen.cpp). */
#pragma GCC optimize ("O3")
#include "Module.h"
#include "FaustModule.h"
#include MODULE_HEADER

using Ops = Modules::FaustModule<MODULE_CLASS>;
#include "descriptor.gen.h"

struct ImageHeader {
  uint32_t magic, version, bytes;
  Modules::CreateFn  create;
  Modules::ComputeFn compute;
  Modules::ClearFn   clear;
  Modules::SetFn     set;
  Modules::NoteFn    note;
  Modules::ReadFn    read;
  Modules::IdleFn    idle;
  const Modules::Module* module;
  const char*        declared;
};

extern "C" __attribute__((section(".image_header"), used))
const ImageHeader nidmi_module_header = {
  0x444F4D4E /* "NMOD" */, 3, Ops::bytes(),
  Ops::create, Ops::compute, Ops::clear, Ops::set, Ops::note, Ops::read, nullptr,
  &M, DECLARED,
};
