/* The imports an external may call (MESURES §396): see Imports.h. One name a line,
 * `{"<name>", …}` — build.sh reads them so. Append; never remove or change a line. */
#include "Imports.h"
#include <math.h>
#include <string.h>
#include <new>

extern "C" {
// libgcc's soft-float helpers: the ESP32-S3's FPU has no division nor double.
float  __divsf3(float, float);
double __adddf3(double, double);
double __subdf3(double, double);
double __muldf3(double, double);
double __divdf3(double, double);
double __floatsidf(int);
double __floatunsidf(unsigned);
int    __fixdfsi(double);
unsigned __fixunsdfsi(double);
float  __truncdfsf2(double);
double __extendsfdf2(float);
int    __eqdf2(double, double);
int    __nedf2(double, double);
int    __ltdf2(double, double);
int    __ledf2(double, double);
int    __gtdf2(double, double);
int    __gedf2(double, double);
int    __unorddf2(double, double);
void   __cxa_pure_virtual();
const void* nidmi_inst_data(uint32_t* bytes);   // Instruments.cpp (§448)
void nidmi_midi_out(int status, int a, int b);   // ModuleMidi.cpp
const char* nidmi_card_text(int what);           // CardText.cpp (§515)
}

namespace Modules {
namespace Imports {
namespace {

using NewFn = void* (*)(size_t);
using DeleteFn = void (*)(void*);
using SizedDeleteFn = void (*)(void*, size_t);

const Import LIST[] = {
  {"memcpy", (const void*)&memcpy},
  {"memmove", (const void*)&memmove},
  {"memset", (const void*)&memset},
  {"strcmp", (const void*)&strcmp},
  {"_Znwj", (const void*)static_cast<NewFn>(&::operator new)},
  {"_ZdlPv", (const void*)static_cast<DeleteFn>(&::operator delete)},
  {"_ZdlPvj", (const void*)static_cast<SizedDeleteFn>(&::operator delete)},
  {"__cxa_pure_virtual", (const void*)&__cxa_pure_virtual},
  {"__divsf3", (const void*)&__divsf3},
  {"__adddf3", (const void*)&__adddf3},
  {"__subdf3", (const void*)&__subdf3},
  {"__muldf3", (const void*)&__muldf3},
  {"__divdf3", (const void*)&__divdf3},
  {"__floatsidf", (const void*)&__floatsidf},
  {"__floatunsidf", (const void*)&__floatunsidf},
  {"__fixdfsi", (const void*)&__fixdfsi},
  {"__fixunsdfsi", (const void*)&__fixunsdfsi},
  {"__truncdfsf2", (const void*)&__truncdfsf2},
  {"__extendsfdf2", (const void*)&__extendsfdf2},
  {"__eqdf2", (const void*)&__eqdf2},
  {"__nedf2", (const void*)&__nedf2},
  {"__ltdf2", (const void*)&__ltdf2},
  {"__ledf2", (const void*)&__ledf2},
  {"__gtdf2", (const void*)&__gtdf2},
  {"__gedf2", (const void*)&__gedf2},
  {"__unorddf2", (const void*)&__unorddf2},
  {"sinf", (const void*)static_cast<float (*)(float)>(&sinf)},
  {"cosf", (const void*)static_cast<float (*)(float)>(&cosf)},
  {"tanf", (const void*)static_cast<float (*)(float)>(&tanf)},
  {"asinf", (const void*)static_cast<float (*)(float)>(&asinf)},
  {"acosf", (const void*)static_cast<float (*)(float)>(&acosf)},
  {"atanf", (const void*)static_cast<float (*)(float)>(&atanf)},
  {"atan2f", (const void*)static_cast<float (*)(float, float)>(&atan2f)},
  {"sinhf", (const void*)static_cast<float (*)(float)>(&sinhf)},
  {"coshf", (const void*)static_cast<float (*)(float)>(&coshf)},
  {"tanhf", (const void*)static_cast<float (*)(float)>(&tanhf)},
  {"expf", (const void*)static_cast<float (*)(float)>(&expf)},
  {"exp2f", (const void*)static_cast<float (*)(float)>(&exp2f)},
  {"logf", (const void*)static_cast<float (*)(float)>(&logf)},
  {"log2f", (const void*)static_cast<float (*)(float)>(&log2f)},
  {"log10f", (const void*)static_cast<float (*)(float)>(&log10f)},
  {"powf", (const void*)static_cast<float (*)(float, float)>(&powf)},
  {"sqrtf", (const void*)static_cast<float (*)(float)>(&sqrtf)},
  {"floorf", (const void*)static_cast<float (*)(float)>(&floorf)},
  {"ceilf", (const void*)static_cast<float (*)(float)>(&ceilf)},
  {"roundf", (const void*)static_cast<float (*)(float)>(&roundf)},
  {"rintf", (const void*)static_cast<float (*)(float)>(&rintf)},
  {"lrintf", (const void*)static_cast<long (*)(float)>(&lrintf)},     // stmlib (§408)
  {"fmodf", (const void*)static_cast<float (*)(float, float)>(&fmodf)},
  {"remainderf", (const void*)static_cast<float (*)(float, float)>(&remainderf)},
  {"sin", (const void*)static_cast<double (*)(double)>(&sin)},
  {"cos", (const void*)static_cast<double (*)(double)>(&cos)},
  {"tan", (const void*)static_cast<double (*)(double)>(&tan)},
  {"exp", (const void*)static_cast<double (*)(double)>(&exp)},
  {"log", (const void*)static_cast<double (*)(double)>(&log)},
  {"pow", (const void*)static_cast<double (*)(double, double)>(&pow)},
  {"sqrt", (const void*)static_cast<double (*)(double)>(&sqrt)},
  {"floor", (const void*)static_cast<double (*)(double)>(&floor)},
  {"fmod", (const void*)static_cast<double (*)(double, double)>(&fmod)},
  {"nidmi_inst_data", (const void*)&nidmi_inst_data},   // what an instrument reads: a mold's model (§448)
  {"nidmi_midi_out", (const void*)&nidmi_midi_out},   // a MIDI message a module sends out of the card (Module.h)
  {"nidmi_card_text", (const void*)&nidmi_card_text},   // the card's address, MAC, chip, composition, as text (§515)
};
constexpr uint16_t N = sizeof(LIST) / sizeof(LIST[0]);

}  // namespace

const void* find(const char* name) {
  for (uint16_t i = 0; i < N; i++)
    if (!strcmp(LIST[i].name, name)) return LIST[i].address;
  return nullptr;
}
uint16_t count() { return N; }
const Import& at(uint16_t i) { return LIST[i < N ? i : 0]; }

}  // namespace Imports
}  // namespace Modules
