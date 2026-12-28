/* WHAT A STEP OF A SEQUENCER COSTS ON THE CARD (PROPOSITION_SEQUENCEURS.md §5 and §8, step 2). Only in an image built for it:
 *   EXTRA=-DNIDMI_SEQUENCER_BENCH bash scripts/cartes/construire.sh <name>
 *   GET /api/diag/sequencers                    each piece alone: cycles, median and worst of 400
 *   GET /api/diag/sequencers?load=4&seconds=20&way=0  as many sequencers at 20 steps a second, at the priority of the scripts' task (way: g_way)
 * then the same again: the answer is the last bench that ended. Read by hardware/bench/sequencers/card.py (app repository).
 *
 * The scripts run on core 0, their texts and settings in PSRAM: so does this. « Cold »: 64 KB of PSRAM read before each call, as the
 * rest of the card does to the cache between two steps. The language does not know these objects yet. Two ways are compared:
 * - READ: the line's text is read at each step, as today: the source (`metro`), the core, then the end of the line, `note.out(1)`,
 *   once a note-on and once a note-off;
 * - PREPARED: a line whose source is a clock and whose end is `note.out(n)` alone is read once; a step is then the time compared, the
 *   core, and its notes written straight out, their ends kept in the sequencer's own places. A trial of it, below. */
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
struct Prepared {                                       // a line read once
  uint32_t due = 0, period = 50, n = 0; uint8_t channel = 1, lines = 0;      // `lines`: 0, step.seq; else a drum of so many notes a step
  struct End { uint32_t at; uint8_t note; bool on; } end[32] = {};
  uint8_t drum[16][64], drumNote[16];
  int turn(const Sequencer::Step& d, uint32_t seed, uint32_t now, ME::Sortie* out) {
    int k = 0;
    auto put = [&](ME::Sortie::Type t, uint8_t note, uint8_t vel) { if (k < ME::MAX_SORTIES) { ME::Sortie& o = out[k++]; o.type = t; o.a = note; o.b = vel; o.canal = channel; } };
    for (End& e : end) if (e.on && (int32_t)(now - e.at) >= 0) { e.on = false; put(ME::Sortie::NoteOff, e.note, 0); }
    if ((int32_t)(now - due) < 0) return k;
    due = now + period; Sequencer::Hit h[16]; uint8_t c = 0;
    if (lines) { for (uint8_t l = 0; l < lines; l++) if (const uint8_t v = drum[l][n & 63]) h[c++] = { drumNote[l], v, 0, 576 }; }
    else c = Sequencer::play(d, seed, n, h);
    n++;
    for (uint8_t i = 0; i < c; i++) for (End& e : end) if (!e.on) { e = { now + period * h[i].len / Sequencer::STEP, h[i].note, true }; put(ME::Sortie::Note, h[i].note, h[i].vel); break; }
    return k;
  }
};
struct Work { ME::Etat own[16]; char read[96]; Prepared one, sixteen, many[16]; Sequencer::Step step, step2; Sequencer::Markov markov, markov2, far; ME::Etat states[3][8]; char line[3][96]; uint32_t cycles[N]; uint8_t wash[WASH]; };
Work* w = nullptr;
String answer = "{\"state\":\"none\"}";
volatile bool busy = false;
volatile uint32_t sink = 0;
int g_load = 0, g_seconds = 0, g_way = 0;             // way: 0 the line read, 1 prepared with a note a step, 2 prepared with sixteen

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
  if (g_load) {                                       // each sequencer: a step every 50 ms, its notes ended 30 ms later, each from its own wake
    TickType_t next = xTaskGetTickCount(); uint64_t spent = 0; uint32_t worst = 0, steps = 0, longest = 0, played = 0;
    for (auto& e : w->own) e.reinitialiser();
    for (int i = 0; i < g_load; i++) { w->many[i] = g_way == 2 ? w->sixteen : w->one; w->many[i].due = 0; w->many[i].channel = i + 1; }
    while (steps < (uint32_t)g_seconds * 20) {
      uint32_t c = 0; at += 50;
      for (int half = 0; half < 2; half++) {
        for (int i = 0; i < g_load; i++) {
          const uint32_t a = ESP.getCycleCount();
          if (g_way) played += w->many[i].turn(w->step, seed, at + half * 30, out);
          else if (!half) { sink = sink + play(w->step, seed, steps, h); ME::Evenement e; e.type = ME::Evenement::Tick; e.instant = at; bool taken; played += ME::executer(w->read, e, out, ME::MAX_SORTIES, taken, &w->own[i], 1, true); }
          else if (!i) played += ME::battreDifferes(at + 30, out, ME::MAX_SORTIES, true);     // every end due, in one go
          const uint32_t one = ESP.getCycleCount() - a; c += one; longest = std::max(longest, one);
        }
        vTaskDelayUntil(&next, pdMS_TO_TICKS(half ? 20 : 30));
      }
      steps++; spent += c; worst = std::max(worst, c);
    }
    answer = String("{\"state\":\"done\",\"mhz\":") + getCpuFrequencyMhz() + ",\"load\":" + g_load + ",\"steps\":" + steps
           + ",\"us_per_round\":" + String((double)spent / steps / getCpuFrequencyMhz(), 1) + ",\"worst_us\":" + worst / getCpuFrequencyMhz()
           + ",\"core0_percent\":" + String((double)spent / getCpuFrequencyMhz() / (g_seconds * 1e6) * 100, 3) + ",\"messages\":" + played + ",\"one_worst_us\":" + longest / getCpuFrequencyMhz() + "}";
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
    piece("prepared_1_note", [&](int) { at += 50; sink = sink + w->one.turn(w->step, seed, at, out) + w->one.turn(w->step, seed, at + 40, out); });
    piece("prepared_16_notes", [&](int) { at += 50; sink = sink + w->sixteen.turn(w->step, seed, at, out) + w->sixteen.turn(w->step, seed, at + 40, out); });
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
      strcpy(w->read, "metro(50) : makenote(96,30) : note.out(1) ;"); w->sixteen.lines = 16; memset(w->sixteen.drum, 90, sizeof w->sixteen.drum); for (int i = 0; i < 16; i++) w->sixteen.drumNote[i] = 36 + i;
      strcpy(w->line[1], "metro(125) ;"); strcpy(w->line[2], "metro(50) : note.out(1) ;");
    }
    g_load = request->hasParam("load") ? constrain(request->getParam("load")->value().toInt(), 1, 16) : 0;
    g_seconds = request->hasParam("seconds") ? constrain(request->getParam("seconds")->value().toInt(), 1, 60) : 20;
    g_way = request->hasParam("way") ? constrain(request->getParam("way")->value().toInt(), 0, 2) : 0;
    busy = true;
    /* The load at the scripts' own priority; the pieces below everything: an interrupted call only moves the worst. */
    if (xTaskCreatePinnedToCore(bench, "seqbench", 8192, nullptr, g_load ? 19 : 1, nullptr, 0) != pdPASS) { busy = false; request->send(507, "application/json", "{}"); return; }
    request->send(202, "application/json", "{\"state\":\"running\"}");
  });
}
#endif
