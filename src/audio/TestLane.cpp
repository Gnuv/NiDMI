/* The test lane (MESURES §412) — TestLane.h says what it is. One writer (the web server, then the loop's
 * stop), one reader (the audio task): a request under a spinlock, adopted at the start of a block. */
#include "TestLane.h"
#include "modules/Module.h"
#include "modules/External.h"
#include "../config/StorageIndex.h"
#include "../config/Live.h"
#include "../server/ServerCore.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>

namespace TestLane {
namespace {

constexpr uint8_t MAX_PARAMS = 40;            // modulelib's PARAMS_MAX_CPP
constexpr float FADE_S = 0.005f;

struct Request {
  const Modules::Module* module = nullptr;   // the firmware's own, or the lane's external; null: stop
  void* mem = nullptr;                       // its state
  uint8_t count = 0;
  float values[MAX_PARAMS];
  float seconds = 0;
  uint32_t seq = 0;
};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
Request req;                   // the writer's, under mux
volatile uint32_t reqSeq = 0;  // read by the audio task without the lock: anything new?

void* mem[Modules::FX_COUNT > 0 ? Modules::FX_COUNT : 1] = {};   // each built-in's state, allocated once

// The audio task's.
volatile uint32_t seenSeq = 0;   // read by status(): a request not adopted yet is what the status says
const Modules::Module* module = nullptr;   // what plays (null: nothing)
void* dsp = nullptr;
uint32_t left = 0;             // frames before it stops by itself
float gain = 0, target = 0;
constexpr size_t CHUNK = 256;
/* Its scratch, 4 × 256 floats, in PSRAM (4 Ko of .bss in internal RAM are paid at the largest block):
   allocated by the first start(), before the request that the audio task adopts. */
float* volatile scratch = nullptr;

// What the status says (written by the audio task, read anywhere).
const Modules::Module* volatile playing = nullptr;
volatile uint32_t leftMs = 0;

/* THE EXTERNAL'S LOADING (§515): what was asked, under `wishLock` (Strings: never under the spinlock); the storage task
 * serves the last wish. A stop, or another start, makes it stale. */
SemaphoreHandle_t wishLock() { static SemaphoreHandle_t m = xSemaphoreCreateMutex(); return m; }
struct Hold { Hold() { xSemaphoreTake(wishLock(), portMAX_DELAY); } ~Hold() { xSemaphoreGive(wishLock()); } };
struct Wish { String id, settings; float seconds = 0; bool on = false; } wish;
String failed;                 // why the last one did not play
volatile uint32_t changes = 0; // a loading began, failed: something to announce
volatile bool jobQueued = false;
void* laneMem = nullptr;       // the external's state: the storage task's
char laneId[32] = "";          // its id, copied: the image that holds it is freed

const char* idOf(const Modules::Module* m) { return m == Modules::External::laneModule() ? laneId : m->id; }

/* `settings` into `r`, in the module's order. */
void settle(Request& r, const Modules::Module* m, const String& settings) {
  r.count = m->paramCount < MAX_PARAMS ? m->paramCount : MAX_PARAMS;
  for (uint8_t i = 0; i < r.count; i++) r.values[i] = m->params[i].def;
  for (int at = 0; at < (int)settings.length();) {
    int end = settings.indexOf(';', at);
    if (end < 0) end = settings.length();
    const int eq = settings.indexOf('=', at);
    if (eq >= at && eq < end) {
      const String name = settings.substring(at, eq);
      const float v = settings.substring(eq + 1, end).toFloat();
      for (uint8_t i = 0; i < r.count; i++)
        if (name.length() ? name == m->params[i].id : i == 0)
          r.values[i] = v < m->params[i].lo ? m->params[i].lo : (v > m->params[i].hi ? m->params[i].hi : v);
    }
    at = end + 1;
  }
}
void post(Request& r) {
  portENTER_CRITICAL(&mux);
  r.seq = req.seq + 1;
  req = r;
  reqSeq = r.seq;
  portEXIT_CRITICAL(&mux);
}
/* Does the audio task no longer play the lane's external, nor will it? */
bool laneFree() {
  const Modules::Module* const ours = Modules::External::laneModule();
  portENTER_CRITICAL(&mux);
  const bool asked = req.seq != seenSeq && req.module == ours;
  portEXIT_CRITICAL(&mux);
  return !asked && playing != ours;
}
void freeLane() {
  vTaskDelay(pdMS_TO_TICKS(20));   // a block the audio task may still be in has ended
  Modules::External::laneRelease();
  heap_caps_free(laneMem);
  laneMem = nullptr;
}
void fail(const String& why) {
  { Hold h; failed = why; }
  changes = changes + 1;
  Serial.printf("[test] %s\n", why.c_str());
}

/* IN THE STORAGE TASK: the wish served, or the external nobody plays any more freed. */
void job() {
  jobQueued = false;
  Wish w;
  { Hold h; w = wish; }
  if (!w.on) {
    if (Modules::External::laneLoaded() && laneFree()) freeLane();
    return;
  }
  auto stale = [&] { Hold h; return !wish.on || wish.id != w.id; };
  String why;
  if (!Modules::External::laneLoaded(w.id.c_str())) {
    if (Modules::External::laneLoaded()) {           // another one there: silenced, then freed
      Request none;
      post(none);
      for (int i = 0; i < 25 && !laneFree(); i++) vTaskDelay(pdMS_TO_TICKS(10));
      if (!laneFree()) why = "la voie de test ne se libère pas (le son est-il arrêté ?)";
      else freeLane();
    }
    const Modules::Module* m = why.length() ? nullptr : Modules::External::laneLoad(w.id.c_str(), why);
    if (m) {
      strlcpy(laneId, m->id, sizeof laneId);
      laneMem = heap_caps_calloc(1, m->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!laneMem) { why = "pas de place en PSRAM"; freeLane(); }
    }
  }
  if (!why.length() && !stale() && !Live::verrouille()) {
    const Modules::Module* m = Modules::External::laneModule();
    Request r;
    r.module = m;
    r.mem = laneMem;
    { Hold h; settle(r, m, wish.settings); r.seconds = wish.seconds; }
    post(r);
  }
  { Hold h; if (wish.id == w.id) wish.on = false; }
  if (why.length()) fail(why);
  changes = changes + 1;
}
void queueJob() {
  if (!__atomic_exchange_n(&jobQueued, true, __ATOMIC_SEQ_CST)) StorageIndex::run(job, false);
}

// The loop's: what it announced last.
const Modules::Module* announced = nullptr;
uint32_t announcedChanges = 0;

}  // namespace

bool start(const char* id, const String& settings, float seconds, String& reason) {
  if (Live::verrouille()) { reason = "carte verrouillee (en jeu)"; return false; }
  if (!scratch) {
    scratch = (float*)heap_caps_calloc(4 * CHUNK, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!scratch) { reason = "pas de place en PSRAM"; return false; }
  }
  if (!(seconds > 0)) seconds = DEFAULT_SECONDS;
  if (seconds > MAX_SECONDS) seconds = MAX_SECONDS;
  for (uint8_t i = 0; i < Modules::FX_COUNT; i++) {
    const Modules::Module* const m = Modules::FX[i];
    if (!m || strcmp(m->id, id)) continue;
    if (!mem[i]) mem[i] = heap_caps_calloc(1, m->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mem[i]) { reason = "pas de place en PSRAM"; return false; }
    { Hold h; wish.on = false; failed = String(); }
    Request r;
    r.module = m;
    r.mem = mem[i];
    r.seconds = seconds;
    settle(r, m, settings);
    post(r);
    return true;
  }
  if (!Modules::External::laneKnows(id)) {
    reason = String("« ") + id + " » n'est ni dans le firmware, ni sur la carte (/externals)";
    return false;
  }
  { Hold h; wish.id = id; wish.settings = settings; wish.seconds = seconds; wish.on = true; failed = String(); }
  changes = changes + 1;
  queueJob();
  return true;
}

void stop() {
  { Hold h; wish.on = false; failed = String(); }
  Request none;
  post(none);
}

String status() {
  const Modules::Module* m = playing;
  uint32_t ms = leftMs;
  portENTER_CRITICAL(&mux);
  if (req.seq != seenSeq) {                       // asked, adopted at the next block (2.5 ms): say what was asked
    m = req.module;
    ms = (uint32_t)(req.seconds * 1000.0f);
  }
  portEXIT_CRITICAL(&mux);
  String loading, error;
  { Hold h; if (wish.on) loading = wish.id; error = failed; }
  /* The external already plays, retuned: it plays. */
  if (m && loading.length() && loading == idOf(m)) loading = String();
  const bool on = m && !loading.length();
  String j = "{\"active\":";
  j += on ? "true" : "false";
  j += ",\"loading\":";
  j += loading.length() ? "true" : "false";
  j += ",\"module\":\"";
  j += loading.length() ? loading : on ? String(idOf(m)) : String();
  j += "\",\"remaining_s\":";
  j += String(on ? ms / 1000.0f : 0.0f, 1);
  j += ",\"max_s\":";
  j += String((int)MAX_SECONDS);
  if (error.length()) j += ",\"error\":\"" + error + "\"";
  j += "}";
  return j;
}

void poll() {
  if (playing && Live::verrouille()) stop();
  const Modules::Module* const m = playing;
  const uint32_t c = changes;
  if (m == announced && c == announcedChanges) return;
  const bool left = announced == Modules::External::laneModule() && m != announced;
  announced = m;
  announcedChanges = c;
  if (left) queueJob();                           // the external no longer plays: its place freed
  const String t = "NIDMI_TEST:" + status();
  nidmi_ws_pousser(t.c_str());
}

void mix(int16_t* out, size_t frames, uint32_t sr) {
  if (reqSeq != seenSeq) {
    Request r;
    portENTER_CRITICAL(&mux);
    r = req;
    portEXIT_CRITICAL(&mux);
    seenSeq = r.seq;
    if (!r.module) target = 0;
    else {
      const Modules::Module* m = r.module;
      if (m != module || !dsp) {                  // another module, or none playing: from silence
        dsp = m->create(r.mem, (int)sr, *m);
        module = m;
        gain = 0;
      }
      if (dsp) for (uint8_t i = 0; i < r.count; i++) m->set(dsp, i, r.values[i]);
      left = (uint32_t)(r.seconds * sr);
      target = dsp ? 1 : 0;
    }
  }
  if (!module || !dsp || !scratch) { playing = nullptr; return; }
  float* const zl = scratch, * const zr = scratch + CHUNK, * const ol = scratch + 2 * CHUNK, * const orr = scratch + 3 * CHUNK;
  const Modules::Module* const m = module;
  const float step = 1.0f / (FADE_S * (float)sr);
  for (size_t done = 0; done < frames;) {
    const size_t n = (frames - done) < CHUNK ? (frames - done) : CHUNK;
    memset(zl, 0, n * sizeof(float)); memset(zr, 0, n * sizeof(float));
    float* in[2] = {zl, zr};
    float* o[2] = {ol, orr};
    m->compute(dsp, (int)n, in, o);
    for (size_t i = 0; i < n; i++) {
      if (left) { if (--left == 0) target = 0; }
      gain = gain < target ? fminf(target, gain + step) : fmaxf(target, gain - step);
      int16_t* p = out + 2 * (done + i);
      const float l = p[0] + ol[i] * gain * 32767.0f, rr = p[1] + orr[i] * gain * 32767.0f;
      p[0] = (int16_t)(l > 32767.f ? 32767.f : (l < -32768.f ? -32768.f : l));
      p[1] = (int16_t)(rr > 32767.f ? 32767.f : (rr < -32768.f ? -32768.f : rr));
    }
    done += n;
  }
  if (target == 0 && gain == 0) {                 // faded out: nothing plays, its state cleared
    m->clear(dsp);
    dsp = nullptr; module = nullptr;
  }
  playing = module;
  leftMs = module ? (uint32_t)((uint64_t)left * 1000u / sr) : 0;
}

}  // namespace TestLane
