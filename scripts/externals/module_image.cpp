/* A MODULE BUILT APART FROM THE FIRMWARE (MESURES §395-397): the same FaustModule<T> the registry
 * compiles in, linked alone (build.sh) and loaded into PSRAM by src/audio/modules/External.cpp.
 * Its header is found by its offset in the image: its operations, its descriptor (descriptor.gen.h,
 * from its module.json) and the text the card declares. The loader relocates it like the rest. */
/* -O3, the regime of the registry that compiles the built-in (Modules.gen.cpp). */
#pragma GCC optimize ("O3")
#define NIDMI_EXTERNAL_IMAGE 1
#include "Module.h"
#include "FaustModule.h"
#include MODULE_HEADER

#ifdef MODULE_CPP
using Ops = MODULE_CLASS;                       // a C++ module: its class offers the operations (§408)
#else
using Ops = Modules::FaustModule<MODULE_CLASS>;
#endif
#include "descriptor.gen.h"

#ifndef MODULE_NOTE
#define MODULE_NOTE Ops::note
#endif
#ifndef MODULE_READ
#define MODULE_READ Ops::read
#endif
#ifndef MODULE_IDLE
#define MODULE_IDLE nullptr
#endif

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
  Ops::create, Ops::compute, Ops::clear, Ops::set, MODULE_NOTE, MODULE_READ, MODULE_IDLE,
  &M, DECLARED,
};
