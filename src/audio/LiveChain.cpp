/* The live chain that waits for its externals (MESURES §467) — LiveChain.h. */
#include "LiveChain.h"
#include "AudioEngine.h"
#include "Effects.h"
#include "Instruments.h"
#include "modules/External.h"
#include "../mapping/CueStore.h"
#include "../server/WebDebugConsole.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace LiveChain {
namespace {

struct Waiting {
  bool     on = false;
  String   keys;
  uint32_t seq = 0, since = 0;
  int      cue = -1;
};
Waiting waiting[2];
SemaphoreHandle_t mutex() { static SemaphoreHandle_t m = xSemaphoreCreateMutex(); return m; }

uint8_t slotNow() {
  const int8_t sc = AudioEngine::slotCourant();
  return sc >= 0 ? (uint8_t)sc : 0;
}

bool apply(uint8_t kind, const String& keys, String& reason) {
  return kind == FX ? Effects::applyKeys(slotNow(), keys, reason)
                    : Instruments::configureFromCue(slotNow(), keys, reason);
}

}  // namespace

Result submit(uint8_t kind, const String& keys, String& reason) {
  if (kind > INST) { reason = "chaine inconnue"; return REFUSED; }
  const uint32_t seq = Modules::External::wantLive(kind, keys);
  xSemaphoreTake(mutex(), portMAX_DELAY);
  Waiting& w = waiting[kind];
  if (seq) {   // an external to load first: the cue plays on with the chain it has
    w.on = true; w.keys = keys; w.seq = seq; w.since = millis(); w.cue = Cues::indexCourant();
    xSemaphoreGive(mutex());
    return PENDING;
  }
  w.on = false;   // a chain ready now replaces one that waited
  w.keys = String();
  xSemaphoreGive(mutex());
  return apply(kind, keys, reason) ? APPLIED : REFUSED;
}

void tick(uint32_t nowMs) {
  for (uint8_t kind = FX; kind <= INST; kind++) {
    if (!waiting[kind].on) continue;   // one load, no lock: nothing waits nearly always
    xSemaphoreTake(mutex(), portMAX_DELAY);
    Waiting& w = waiting[kind];
    if (!w.on) { xSemaphoreGive(mutex()); continue; }
    if (w.cue != Cues::indexCourant()) {   // another cue plays: it brought its own line
      w.on = false; w.keys = String();
      xSemaphoreGive(mutex());
      continue;
    }
    const bool late = nowMs - w.since >= WAIT_MAX_MS;
    if (!late && !Modules::External::readyFor(w.keys, w.seq)) { xSemaphoreGive(mutex()); continue; }
    const String keys = w.keys;
    const uint32_t waited = nowMs - w.since;
    w.on = false; w.keys = String();
    xSemaphoreGive(mutex());
    String reason;
    const char* what = kind == FX ? "effets" : "instruments";
    if (apply(kind, keys, reason))
      NIDMI_WEB_LOG("[audio] %s de la cue en cours appliques apres %u ms (externals charges)", what, (unsigned)waited);
    else
      NIDMI_WEB_LOG("[audio] %s de la cue en cours, apres %u ms : %s", what, (unsigned)waited, reason.c_str());
  }
}

}  // namespace LiveChain
