#include "ModuleMidi.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include "MidiRouter.h"
#include "../Globals.h"

namespace {
constexpr uint32_t PLACES = 1024, KEPT = 256;       // KEPT: for the note-offs alone
uint32_t* ring = nullptr;                           // status << 16 | a << 8 | b
volatile uint32_t in = 0, out = 0;
volatile uint32_t sentCount = 0, lostCount = 0;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;    // several writers: the audio task, a clear from another
}  // namespace

extern "C" void nidmi_midi_out(int status, int a, int b) {
  if (!ring || status < 0x80 || status > 0xFF) return;
  const bool off = (status & 0xF0) == 0x80 || ((status & 0xF0) == 0x90 && !b);
  const uint32_t m = (uint32_t)status << 16 | (uint32_t)(a & 127) << 8 | (uint32_t)(b & 127);
  portENTER_CRITICAL(&mux);
  if (in - out < (off ? PLACES : PLACES - KEPT)) { ring[in % PLACES] = m; in = in + 1; }
  else lostCount = lostCount + 1;
  portEXIT_CRITICAL(&mux);
}

namespace ModuleMidi {
void begin() {
  if (!ring) ring = (uint32_t*)heap_caps_malloc(PLACES * sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
void flush() {
  for (int k = 0; k < 128 && out != in; k++) {      // more than a turn's: the next one, a millisecond later
    portENTER_CRITICAL(&mux);
    const uint32_t m = ring[out % PLACES];
    out = out + 1;
    portEXIT_CRITICAL(&mux);
    g_midiRouter.sendOutside((uint8_t)(m >> 16), (uint8_t)(m >> 8), (uint8_t)m);
    sentCount = sentCount + 1;
  }
}
uint32_t sent() { return sentCount; }
uint32_t lost() { return lostCount; }
}  // namespace ModuleMidi
