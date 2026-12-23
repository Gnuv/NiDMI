#include "MidiRest.h"
#include <Arduino.h>
#include <atomic>
#include <esp_freertos_hooks.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace MidiRest {
namespace {

std::atomic<uint32_t> idleAtMs{0};       // when IDLE0 last ran, as its own hook says
std::atomic<uint32_t> nRests{0}, restMs{0}, gapMaxMs{0};
uint32_t workSinceUs = 0;                // MidiTask only

bool onIdle0() { idleAtMs.store(millis(), std::memory_order_relaxed); return true; }

/* After how long without IDLE0, how much work between two rests, and how long a rest (ticks of 1 ms). The watchdog
 * restarts at 5 s: at 2.5 s the task gives nearly everything away, whatever it costs the messages. */
struct Step { uint32_t gapMs, workUs; TickType_t rest; };
constexpr Step STEPS[] = {{2500, 0, 20}, {1000, 2000, 4}, {20, 5000, 2}};

}  // namespace

void begin() {
  idleAtMs = millis();
  esp_register_freertos_idle_hook_for_cpu(onIdle0, 0);
}

void giveWay() {
  const uint32_t gap = millis() - idleAtMs.load(std::memory_order_relaxed);
  if (gap > gapMaxMs.load(std::memory_order_relaxed)) gapMaxMs.store(gap, std::memory_order_relaxed);
  const uint32_t now = micros();
  for (const Step& s : STEPS) {
    if (gap < s.gapMs) continue;
    if (now - workSinceUs < s.workUs) return;
    const uint32_t t0 = millis();
    vTaskDelay(s.rest);
    nRests.fetch_add(1, std::memory_order_relaxed);
    restMs.fetch_add(millis() - t0, std::memory_order_relaxed);
    workSinceUs = micros();
    return;
  }
  workSinceUs = now;      // IDLE0 runs: nothing is owed
}

void stats(Stats& s) { s.rests = nRests; s.restedMs = restMs; s.idleGapMaxMs = gapMaxMs; }
void reset() { nRests = 0; restMs = 0; gapMaxMs = 0; }

}  // namespace MidiRest
