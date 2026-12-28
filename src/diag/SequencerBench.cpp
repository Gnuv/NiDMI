/* WHAT A STEP OF A SEQUENCER COSTS ON THE CARD (PROPOSITION_SEQUENCEURS.md §5 and §8, step 2). Only in an image built for it:
 *   EXTRA=-DNIDMI_SEQUENCER_BENCH bash scripts/cartes/construire.sh <name>
 *   GET /api/diag/sequencers                    each piece alone: cycles, median and worst of 400
 *   GET /api/diag/sequencers?load=4&seconds=20  as many sequencers at 20 steps a second, in place of the scripts' task
 * then the same again: the answer is the last bench that ended. Read by hardware/bench/sequencers/card.py (app repository).
 *
 * The scripts run on core 0, their texts and settings in PSRAM: so does this. « Cold »: 64 KB of PSRAM read before each call, as the
 * rest of the card does to the cache between two steps. The language does not know these objects yet: a step is put together from
 * what exists, the source's line (`metro`), the core, and the end of the line replayed once a note-on and once a note-off. */
#ifdef NIDMI_SEQUENCER_BENCH
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include "../mapping/MappingEngine.h"
#include "../mapping/SequencerCore.h"

namespace {
using ME = MappingEngine;
constexpr int N = 400;
constexpr size_t WASH = 64 * 1024;
struct Work { Sequencer::Step step, step2; Sequencer::Markov markov, markov2, far; ME::Etat states[3][8]; char line[3][96]; uint32_t cycles[N]; uint8_t wash[WASH]; };
Work* w = nullptr;
String answer = "{\"state\":\"none\"}";
volatile bool busy = false;
volatile uint32_t sink = 0;
int g_load = 0, g_seconds = 0;

void wash() { uint32_t s = 0; for (size_t i = 0; i < WASH; i += 32) s += w->wash[i]; sink = sink + s; }

template <class F> void piece(const char* name, F f) {
  for (int cold = 0; cold < 2; cold++) {
    for (int i = 0; i < N; i++) {
      if (cold) wash();
      const uint32_t a = ESP.getCycleCount(); f(i); w->cycles[i] = ESP.getCycleCount() - a;
      if (i % 20 == 19) vTaskDelay(1);
    }
    std::sort(w->cycles, w->cycles + N);
    answer += String(",\"") + name + (cold ? "_cold" : "") + "\":[" + w->cycles[N / 2] + "," + w->cycles[N - 1 - N / 20] + "," + w->cycles[N - 1] + "]";
  }
}
int run(int line, uint32_t at, ME::Sortie* out) {
  ME::Evenement e; e.type = ME::Evenement::Tick; e.instant = at; bool taken;
  return ME::executer(w->line[line], e, out, ME::MAX_SORTIES, taken, w->states[line], 8, true);
}

void bench(void*) {
  using namespace Sequencer;
  ME::Sortie* out = new ME::Sortie[ME::MAX_SORTIES]; Hit h[HITS_MAX]; Walk walk1, walk2; uint32_t at = 1000;
  const uint32_t seed = seedOf("melody", 6, 0);
  if (g_load) {                                       // each sequencer: a step every 50 ms, one note, its end at the next turn
    const TickType_t t0 = xTaskGetTickCount(); TickType_t next = t0; uint64_t spent = 0; uint32_t worst = 0, steps = 0;
    while (xTaskGetTickCount() - t0 < pdMS_TO_TICKS(g_seconds * 1000)) {
      const uint32_t a = ESP.getCycleCount();
      for (int i = 0; i < g_load; i++) {
        at += 50; run(2, at, out);
        if (i & 1) { reach(w->markov, seed, walk1, steps, 32); sink = sink + play(w->markov, walk(w->markov, seed, walk1), h); }
        else sink = sink + play(w->step, seed, steps, h);
        run(1, at, out); ME::battreDifferes(at + 40, out, ME::MAX_SORTIES, true);
      }
      steps++;
      const uint32_t c = ESP.getCycleCount() - a; spent += c; worst = std::max(worst, c);
      vTaskDelayUntil(&next, pdMS_TO_TICKS(50));
    }
    answer = String("{\"state\":\"done\",\"mhz\":") + getCpuFrequencyMhz() + ",\"load\":" + g_load + ",\"steps\":" + steps
           + ",\"us_per_round\":" + String((double)spent / steps / getCpuFrequencyMhz(), 1) + ",\"worst_us\":" + worst / getCpuFrequencyMhz()
           + ",\"core0_percent\":" + String((double)spent / getCpuFrequencyMhz() / (g_seconds * 1e6) * 100, 3) + "}";
  } else {
    answer = String("{\"state\":\"done\",\"mhz\":") + getCpuFrequencyMhz() + ",\"core\":" + xPortGetCoreID();
    piece("nothing", [&](int) {});
    piece("step_1_note", [&](int i) { sink = sink + play(w->step, seed, i, h); });
    piece("step_4_notes", [&](int i) { sink = sink + play(w->step2, seed, i, h); });
    piece("markov_8", [&](int i) { reach(w->markov, seed, walk1, i, 32); sink = sink + play(w->markov, walk(w->markov, seed, walk1), h); });
    piece("markov_16", [&](int i) { reach(w->markov2, seed, walk2, i, 32); sink = sink + play(w->markov2, walk(w->markov2, seed, walk2), h); });
    piece("markov_catch_up_32", [&](int i) { Walk late; sink = sink + reach(w->far, seed, late, 100000 + i, 32); });   // no forced place to help: 32 steps retaken
    piece("today_note_on", [&](int) { at += 125; run(0, at, out); ME::battreDifferes(at + 60, out, ME::MAX_SORTIES, true); });   // seq() : makenote() : note.out(), both its notes
    piece("line_source", [&](int) { at += 125; run(1, at, out); });
    piece("line_source_out", [&](int) { at += 125; run(2, at, out); });
    { ME::Sortie* o = out; piece("replay_empty", [&](int) { at += 125; ME::battreDifferes(at, o, ME::MAX_SORTIES, true); }); }
    answer += "}";
  }
  delete[] out;
  busy = false; vTaskDelete(nullptr);
}
}  // namespace

void setupSequencerBench(AsyncWebServer& server) {
  server.on("/api/diag/sequencers", HTTP_GET, [](AsyncWebServerRequest* request) {
    using namespace Sequencer;
    if (busy) { request->send(202, "application/json", "{\"state\":\"running\"}"); return; }
    if (request->hasParam("read")) { request->send(200, "application/json", answer); return; }
    if (!w) {
      void* p = heap_caps_malloc(sizeof(Work), MALLOC_CAP_SPIRAM); if (!p) { request->send(507, "application/json", "{}"); return; }
      w = new (p) Work(); memset(w->wash, 1, WASH);
      memset(w->step2.repeat, 4, sizeof w->step2.repeat);
      w->markov2.places = 16; memset(w->markov2.link, 9, sizeof w->markov2.link); memset(w->markov.link, 9, sizeof w->markov.link); w->far = w->markov2; 
      strcpy(w->line[0], "metro(125) : seq(48,60,55,63,60,67,58,55) : makenote(96,60) : note.out(1) ;");
      strcpy(w->line[1], "metro(125) ;"); strcpy(w->line[2], "metro(50) : note.out(1) ;");
    }
    g_load = request->hasParam("load") ? constrain(request->getParam("load")->value().toInt(), 1, 16) : 0;
    g_seconds = request->hasParam("seconds") ? constrain(request->getParam("seconds")->value().toInt(), 1, 60) : 20;
    busy = true;
    /* The load at the scripts' own priority; the pieces below everything: an interrupted call only moves the worst. */
    if (xTaskCreatePinnedToCore(bench, "seqbench", 8192, nullptr, g_load ? 19 : 1, nullptr, 0) != pdPASS) { busy = false; request->send(507, "application/json", "{}"); return; }
    request->send(202, "application/json", "{\"state\":\"running\"}");
  });
}
#endif
