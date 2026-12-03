/* A MODULE BUILT APART FROM THE FIRMWARE (spike, MESURES §395): the same FaustModule<T> the
 * registry compiles in, linked alone and loaded into PSRAM by src/audio/modules/External.cpp.
 * Its first bytes are this header: the loader relocates it like the rest, then calls through it. */
/* -O3, the regime of the registry that compiles the built-in (Modules.gen.cpp). */
#pragma GCC optimize ("O3")
#include "../../../src/audio/modules/FaustModule.h"
#include MODULE_HEADER

using Ops = Modules::FaustModule<MODULE_CLASS>;

struct ImageHeader {
  uint32_t magic, version, bytes;
  Modules::CreateFn  create;
  Modules::ComputeFn compute;
  Modules::ClearFn   clear;
  Modules::SetFn     set;
  Modules::NoteFn    note;
};

extern "C" __attribute__((section(".image_header"), used))
const ImageHeader nidmi_module_header = {
  0x444F4D4E /* "NMOD" */, 1, Ops::bytes(),
  Ops::create, Ops::compute, Ops::clear, Ops::set, Ops::note,
};
