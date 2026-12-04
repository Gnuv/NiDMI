/* The test lane (MESURES §412) — TestLane.h says what it is. One writer (the web server, then the loop's
 * stop), one reader (the audio task): a request under a spinlock, adopted at the start of a block. */
#include "TestLane.h"
#include "modules/Module.h"
#include "../config/Live.h"
#include "../server/ServerCore.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <math.h>
#include <string.h>

namespace TestLane {
namespace {

constexpr uint8_t MAX_PARAMS = 32;
constexpr float FADE_S = 0.005f;

struct Request {
  int8_t kind = -1;            // a place of Modules::FX (the firmware's own), −1: stop
  uint8_t count = 0;
  float values[MAX_PARAMS];
  float seconds = 0;
  uint32_t seq = 0;
};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
Request req;                   // the writer's, under mux
volatile uint32_t reqSeq = 0;  // read by the audio task without the lock: anything new?

void* mem[Modules::FX_COUNT > 0 ? Modules::FX_COUNT : 1] = {};   // each module's state, allocated once

// The audio task's.
volatile uint32_t seenSeq = 0;   // read by status(): a request not adopted yet is what the status says
int8_t kind = -1;              // what plays (−1: nothing)
void* dsp = nullptr;
uint32_t left = 0;             // frames before it stops by itself
float gain = 0, target = 0;
constexpr size_t CHUNK = 256;
/* Its scratch, 4 × 256 floats, in PSRAM (4 Ko of .bss in internal RAM are paid at the largest block):
   allocated by the first start(), before the request that the audio task adopts. */
float* volatile scratch = nullptr;

// What the status says (written by the audio task, read anywhere).
volatile int8_t playing = -1;
volatile uint32_t leftMs = 0;

// The loop's: what it announced last.
int8_t announced = -1;

}  // namespace

bool start(const char* id, const float* values, uint8_t count, float seconds, String& reason) {
  if (Live::verrouille()) { reason = "carte verrouillee (en jeu)"; return false; }
  int8_t k = -1;
  for (uint8_t i = 0; i < Modules::FX_COUNT; i++)
    if (Modules::FX[i] && !strcmp(Modules::FX[i]->id, id)) { k = (int8_t)i; break; }
  if (k < 0) { reason = String("« ") + id + " » n'est pas un module du firmware"; return false; }
  const Modules::Module* m = Modules::FX[k];
  if (!scratch) {
    scratch = (float*)heap_caps_calloc(4 * CHUNK, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!scratch) { reason = "pas de place en PSRAM"; return false; }
  }
  if (!mem[k]) {
    mem[k] = heap_caps_calloc(1, m->bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mem[k]) { reason = "pas de place en PSRAM"; return false; }
  }
  if (!(seconds > 0)) seconds = DEFAULT_SECONDS;
  if (seconds > MAX_SECONDS) seconds = MAX_SECONDS;
  portENTER_CRITICAL(&mux);
  req.kind = k;
  req.count = m->paramCount < MAX_PARAMS ? m->paramCount : MAX_PARAMS;
  for (uint8_t i = 0; i < req.count; i++) {
    const float v = (i < count && !isnan(values[i])) ? values[i] : m->params[i].def;
    req.values[i] = v < m->params[i].lo ? m->params[i].lo : (v > m->params[i].hi ? m->params[i].hi : v);
  }
  req.seconds = seconds;
  req.seq = req.seq + 1;
  reqSeq = req.seq;
  portEXIT_CRITICAL(&mux);
  return true;
}

void stop() {
  portENTER_CRITICAL(&mux);
  req.kind = -1;
  req.seq = req.seq + 1;
  reqSeq = req.seq;
  portEXIT_CRITICAL(&mux);
}

String status() {
  int8_t k = playing;
  uint32_t ms = leftMs;
  portENTER_CRITICAL(&mux);
  if (req.seq != seenSeq) {                       // asked, adopted at the next block (2.5 ms): say what was asked
    k = req.kind;
    ms = (uint32_t)(req.seconds * 1000.0f);
  }
  portEXIT_CRITICAL(&mux);
  String j = "{\"active\":";
  j += k >= 0 ? "true" : "false";
  j += ",\"module\":\"";
  if (k >= 0) j += Modules::FX[k]->id;
  j += "\",\"remaining_s\":";
  j += String(k >= 0 ? ms / 1000.0f : 0.0f, 1);
  j += ",\"max_s\":";
  j += String((int)MAX_SECONDS);
  j += "}";
  return j;
}

void poll() {
  if (playing >= 0 && Live::verrouille()) stop();
  const int8_t k = playing;
  if (k == announced) return;
  announced = k;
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
    if (r.kind < 0) target = 0;
    else {
      const Modules::Module* m = Modules::FX[r.kind];
      if (r.kind != kind || !dsp) {               // another module, or none playing: from silence
        dsp = m->create(mem[r.kind], (int)sr, *m);
        kind = r.kind;
        gain = 0;
      }
      if (dsp) for (uint8_t i = 0; i < r.count; i++) m->set(dsp, i, r.values[i]);
      left = (uint32_t)(r.seconds * sr);
      target = dsp ? 1 : 0;
    }
  }
  if (kind < 0 || !dsp || !scratch) return;
  float* const zl = scratch, * const zr = scratch + CHUNK, * const ol = scratch + 2 * CHUNK, * const orr = scratch + 3 * CHUNK;
  const Modules::Module* m = Modules::FX[kind];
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
    dsp = nullptr; kind = -1;
  }
  playing = kind;
  leftMs = kind >= 0 ? (uint32_t)((uint64_t)left * 1000u / sr) : 0;
}

}  // namespace TestLane
