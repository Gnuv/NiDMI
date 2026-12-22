#include "SfzStream.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "SdClusters.h"
#include "SdStream.h"
#include "../config/SdSpiDisk.h"
#include "../server/WebDebugConsole.h"

namespace SfzStream {

struct Source {
  Source*          next;
  SdClusters::Map* map;                         // null: the card went, and the file did not come back with it
  uint32_t         dataOffset, frames;
  uint8_t          fileChannels, channels;
  const void*      tail;                        // frames [tailFrom, tailFrom + tailFrames): what follows its loop
  uint32_t         tailFrom, tailFrames;
  char             path[1];
};

namespace {

constexpr uint32_t CHUNK = 8192;                // read in one go: 3.3 ms at 40 MHz
constexpr uint32_t GUARD = 8;                   // frames kept behind the voice
constexpr uint32_t FIRST_GUESS = 800;           // bytes per ms, until a read was timed
constexpr float    SHARE = 0.85f;               // of the bandwidth measured, less what the clips of the play lists take
constexpr uint32_t TIGHT_MS = 60;

constexpr uint32_t ALIGN = 256;                 // frames: whole sectors, in mono as in stereo

/* PLACES. What a voice reads is laid in its ring at `frame + shift`, the shift a multiple of ALIGN so that a sector
 * always falls the same way. A plain sound: 0 all along. A loop: lap k at k * `step`, each of them [again, loopEnd] as
 * the file has it, but for the frame at loopEnd: the loop's first again (`seam`), the neighbour of the last one played.
 * `step` 0: the loop stays in the ring.
 * After the release: `outShift`, from the end of the tail on. Places are compared by their signed difference. */
struct Stream {
  // the audio's
  volatile uint8_t   active;
  uint8_t            engine, voice, leaving;
  sfz16_voice_state* v;
  Source*            source;
  uint32_t           from, end;                 // frames to bring: [from, end)
  float              pace;                      // frames of the sound per ms
  float              rate;                      // bytes of the card per ms
  volatile uint32_t  seq;                       // a request: the reader starts over
  volatile uint32_t  consumer;                  // the place of the first frame the voice still needs of the ring
  volatile uint32_t  slack;                     // ... and what it plays from memory before it
  uint32_t           age;                       // which note of the voice
  volatile float     demand;                    // `rate`, or 0 once its loop stays in the ring
  uint8_t            loop;
  volatile uint8_t   exit;                      // released, during lap `exitLap`
  uint32_t           again, loopStart, loopEnd, step, exitLap, outFrom, outShift;
  int16_t            seam[2];                   // from the memory, or from the reader when the first lap passes there
  // the reader's
  volatile uint32_t  seen, hi;                  // the places below `hi` have come, for the request `seen`
  uint32_t           at, shift, lap;            // the next frame to read, and where it goes
  volatile uint8_t   out;                       // it reads what follows the loop
  volatile uint8_t   idle;                      // nothing more to read, for now or at all
  volatile uint32_t  peak;                      // of the last chunk (UINT32_MAX: none yet)
  uint32_t           retryAt;
  uint8_t*           ring;                      // RING_BYTES, then its first frame again
};

struct State {
  Stream   streams[RINGS];
  int8_t   of[4][SFZ16_MAX_VOICES];             // the stream of a voice, -1: none
  uint32_t faded, starved, errors, chunks, mostStreams, worstUs;
};
State* volatile _st = nullptr;                  // in PSRAM; there while a kit is streamed
uint8_t*        _temp = nullptr;                // a stereo chunk to fold
Source* volatile _sources = nullptr;
volatile float   _bandwidth = 0;                // bytes per ms, measured
TaskHandle_t     _reader = nullptr;
StaticTask_t*    _tcb = nullptr;

StaticSemaphore_t _lockBuffer;
SemaphoreHandle_t _lock = xSemaphoreCreateMutexStatic(&_lockBuffer);
struct Lock { Lock() { xSemaphoreTake(_lock, portMAX_DELAY); } ~Lock() { xSemaphoreGive(_lock); } };

/* A ring is laid so that its end falls on the end of a sector of the card: chunks are whole sectors, read in place. */
inline uint32_t frameBytes(const Source* s) { return s->channels * 2u; }
inline uint32_t inRing(const Source* s, uint32_t frame) {
  const uint32_t bias = s->channels == s->fileChannels ? (s->dataOffset & 508u) : 0u;
  return (frame + bias / frameBytes(s)) % (RING_BYTES / frameBytes(s));
}

float share() { return (_bandwidth > 0 ? (float)_bandwidth : (float)FIRST_GUESS) * SHARE - (float)SdStream::askedKbs(); }

inline uint32_t lapEnd(const Stream& x) { return x.loopEnd + 1 + x.exitLap * x.step; }    // the place after the last lap's

float leftMs(const Stream& x) {
  uint32_t hi = x.seen == x.seq ? x.hi : x.from;
  if (x.exit && !x.out && (int32_t)(hi - lapEnd(x)) > 0) hi = lapEnd(x);
  const int32_t left = (int32_t)(hi - x.consumer);
  return (float)((left > 0 ? left : 0) + x.slack) / x.pace;
}

/* Where the reader goes next, once a lap is read or the key released. */
void _turn(Stream& x) {
  const bool exit = __atomic_load_n(&x.exit, __ATOMIC_ACQUIRE);
  if (!x.loop || x.out) return;
  const bool done = x.at > x.loopEnd;
  if (exit && (x.lap > x.exitLap || (done && (x.lap == x.exitLap || !x.step)))) {
    x.at = x.outFrom; x.shift = x.outShift;
    __atomic_store_n(&x.hi, x.at + x.shift, __ATOMIC_RELEASE);
    __atomic_store_n(&x.out, (uint8_t)1, __ATOMIC_RELEASE);
  } else if (done && x.step) {
    x.lap++;
    x.at = x.again; x.shift = x.lap * x.step;
    __atomic_store_n(&x.hi, x.at + x.shift, __ATOMIC_RELEASE);
  }
}

/* One chunk for `x`. Under the lock. False: nothing to do for it now. */
bool _fill(Stream& x) {
  const uint32_t s = __atomic_load_n(&x.seq, __ATOMIC_ACQUIRE);
  Source* src = x.source;
  const uint32_t from = x.from;
  __sync_synchronize();
  if (!x.active || !src || x.seq != s) return false;
  if (x.seen != s) {
    x.at = from; x.shift = 0; x.lap = 0; x.out = 0; x.idle = 0;
    x.hi = from; x.peak = UINT32_MAX; x.retryAt = 0;
    __atomic_store_n(&x.seen, s, __ATOMIC_RELEASE);
  }
  _turn(x);
  const uint32_t end = x.loop && !x.out ? x.loopEnd + 1 : x.end, frame = x.at, hi = frame + x.shift;
  x.idle = frame >= end;
  if (x.idle || !src->map) return false;
  if (x.retryAt && (int32_t)(millis() - x.retryAt) < 0) return false;
  const uint32_t fb = frameBytes(src), cap = RING_BYTES / fb, at = inRing(src, hi), fileFrame = src->fileChannels * 2u;
  const uint32_t offset = src->dataOffset + frame * fileFrame;
  uint32_t n = (CHUNK - (offset & 511u)) / fileFrame;
  const bool looped = x.loop && !x.out;
  if (n > end - frame) n = end - frame;
  if (looped) n = frame == x.loopEnd ? 1 : n < x.loopEnd - frame ? n : x.loopEnd - frame;
  if (n > cap - at) n = cap - at;
  const uint32_t base = x.consumer;
  if ((int32_t)(hi + n - (base + cap - GUARD)) > 0) return false;  // no room for it yet
  const bool fold = src->channels < src->fileChannels;
  int16_t* dst = (int16_t*)(x.ring + at * fb);
  if (looped && frame == x.loopEnd) {
    memcpy(dst, x.seam, fb);
    if (at == 0) memcpy(x.ring + RING_BYTES, x.ring, fb);
    x.at = frame + 1;
    __atomic_store_n(&x.hi, hi + 1, __ATOMIC_RELEASE);
    return true;
  }
  SdClusters::Status status;
  const int64_t t0 = esp_timer_get_time();
  const size_t got = SdClusters::read(src->map, offset, fold ? _temp : (uint8_t*)dst, n * fileFrame, status);
  const uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
  if (got != n * fileFrame) {                                      // the card: SdCard watches it, and says when it is back
    _st->errors++;
    x.retryAt = (millis() + 40) | 1;
    return false;
  }
  if (us > _st->worstUs) _st->worstUs = us;
  timed(got, us);
  if (fold) sfz16_fold(dst, (const int16_t*)_temp, n);
  if (at == 0) memcpy(x.ring + RING_BYTES, x.ring, fb);
  if (looped && x.loopStart - frame < n) memcpy(x.seam, dst + (x.loopStart - frame) * src->channels, fb);
  uint32_t peak = 0;
  for (uint32_t i = 0; i < n * src->channels; i += 15) { const uint32_t a = (uint32_t)abs((int)dst[i]); if (a > peak) peak = a; }
  x.peak = peak;
  x.retryAt = 0;
  _st->chunks++;
  x.at = frame + n;
  __atomic_store_n(&x.hi, hi + n, __ATOMIC_RELEASE);
  return true;
}

/* The voices in the order of their need. It sleeps a tick now and then even when they all ask: the tasks below it live. */
void _readerTask(void*) {
  uint32_t busy = 0;
  for (;;) {
    bool any = false, did = false;
    {
      Lock lock;
      State* st = _st;
      if (st) {
        uint32_t tried = 0;
        for (uint8_t round = 0; round < RINGS && !did; round++) {
          int best = -1; float least = 0;
          for (uint8_t i = 0; i < RINGS; i++) {
            if (!st->streams[i].active || (tried & (1u << i))) continue;
            any = true;
            const float left = leftMs(st->streams[i]);
            if (best < 0 || left < least) { best = i; least = left; }
          }
          if (best < 0) break;
          tried |= 1u << best;
          did = _fill(st->streams[best]);
        }
      }
    }
    if (did && ++busy < 8) { taskYIELD(); continue; }
    busy = 0;
    ulTaskNotifyTake(pdTRUE, any ? 1 : pdMS_TO_TICKS(500));
  }
}

}  // namespace

// ── the sd-card task ─────────────────────────────────────────────────────────

void timed(uint32_t bytes, uint32_t us) {
  if (bytes < 4096 || !us) return;                                 // a short read says little of the bandwidth
  const float now = (float)bytes * 1000.0f / (float)us, was = _bandwidth;
  _bandwidth = was > 0 ? was + (now - was) * 0.02f : now;
}

/* The clusters of a file, if it still holds what is read of it. */
/* The files may have moved: found again, one opening each; the first alone is compared with what FatFs reads. */
SdClusters::Map* _mapOf(const char* path, uint32_t bytes, bool check) {
  SdClusters::Start start = { 0, 0 };
  SdClusters::Map* map = SdSpiDisk::fileStart(path, start.cluster, start.bytes) ? SdClusters::mapFrom(path, start, check) : nullptr;
  if (map && SdClusters::fileBytes(map) < bytes) { SdClusters::release(map); map = nullptr; }
  return map;
}

Source* open(SdClusters::Map* map, const char* path, uint32_t dataOffset, uint32_t frames, uint8_t fileChannels, uint8_t channels) {
  Source* s = (Source*)heap_caps_calloc(1, sizeof(Source) + strlen(path), MALLOC_CAP_SPIRAM);
  if (!s) return nullptr;
  strcpy(s->path, path);
  s->map = map; s->dataOffset = dataOffset; s->frames = frames; s->fileChannels = fileChannels; s->channels = channels;
  Lock lock;
  s->next = _sources;
  _sources = s;
  return s;
}

void tail(Source* s, const void* data, uint32_t from, uint32_t frames) { s->tail = data; s->tailFrom = from; s->tailFrames = frames; }

void close(Source* s) {
  if (!s) return;
  Lock lock;
  if (_st) for (Stream& x : _st->streams) if (x.source == s) { x.active = 0; x.source = nullptr; }
  for (Source* volatile* p = &_sources; *p; p = &(*p)->next) if (*p == s) { *p = s->next; break; }
  if (s->map) SdClusters::release(s->map);
  heap_caps_free(s);
}

void remounted() {
  const uint32_t t0 = millis();
  uint32_t n = 0;
  for (Source* s = _sources; s; s = s->next) {                     // this task alone changes the list
    SdClusters::Map* map = _mapOf(s->path, s->dataOffset + s->frames * s->fileChannels * 2u, s == _sources);
    if (++n % 8 == 0) vTaskDelay(1);                               // core 0's IDLE task
    Lock lock;
    if (s->map) SdClusters::release(s->map);
    s->map = map;
  }
  if (n) NIDMI_WEB_LOG("[sfz] SD revenue : %u sons lus pendant le jeu retrouves en %u ms", (unsigned)n, (unsigned)(millis() - t0));
}

bool prepare() {
  if (_st) return true;
  State* st = (State*)heap_caps_calloc(1, sizeof(State), MALLOC_CAP_SPIRAM);
  uint8_t* rings = (uint8_t*)heap_caps_aligned_alloc(16, RINGS_BYTES, MALLOC_CAP_SPIRAM);
  if (!_temp) _temp = (uint8_t*)heap_caps_malloc(CHUNK, MALLOC_CAP_SPIRAM);
  if (!_reader) {
    /* The stack in PSRAM: nothing here touches the flash. The task stays, asleep, once born. */
    constexpr uint32_t STACK = 5120;
    static StackType_t* stack = nullptr;
    if (!stack) stack = (StackType_t*)heap_caps_malloc(STACK, MALLOC_CAP_SPIRAM);
    if (!_tcb) _tcb = (StaticTask_t*)heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (stack && _tcb) _reader = xTaskCreateStaticPinnedToCore(_readerTask, "sfz-stream", STACK, nullptr, 3, stack, _tcb, 0);
  }
  if (!st || !rings || !_temp || !_reader) { heap_caps_free(st); heap_caps_free(rings); return false; }
  for (uint8_t i = 0; i < RINGS; i++) st->streams[i].ring = rings + i * (RING_BYTES + 4);
  memset(st->of, -1, sizeof st->of);
  Lock lock;
  __atomic_store_n(&_st, st, __ATOMIC_RELEASE);
  return true;
}

void rest() {
  if (!_st || _sources) return;
  State* st = _st;
  { Lock lock; _st = nullptr; }
  vTaskDelay(pdMS_TO_TICKS(20));                                   // the audio may be in a block that saw it
  heap_caps_free(st->streams[0].ring);
  heap_caps_free(st);
}

void giveWay() {
  for (int i = 0; i < 10; i++) {
    bool tight = false;
    if (State* st = _st) for (Stream& x : st->streams) if (x.active && !x.idle && leftMs(x) < TIGHT_MS) tight = true;
    if (!tight) return;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

// ── the audio task ───────────────────────────────────────────────────────────

void sweep() {
  State* st = __atomic_load_n(&_st, __ATOMIC_ACQUIRE);
  if (!st) return;
  for (uint8_t i = 0; i < RINGS; i++) {
    Stream& x = st->streams[i];
    int8_t& of = st->of[x.engine][x.voice];
    if (x.active && x.v->active && x.v->sample->source == x.source && x.v->age == x.age) continue;   // else its voice ended, or plays another note
    if (x.active) x.active = 0;
    if (of == (int8_t)i) of = -1;
  }
}

/* It leaves its loop (loop_sustain, its key released or told to leave): it plays its lap to the end, then what follows. */
static bool _letGo(Stream& x) {
  if (!x.loop || x.exit || sfz16_looping(x.v)) return false;
  x.exitLap = x.step ? x.v->laps : 0;
  x.outFrom = x.source->tailFrom + x.source->tailFrames - 1;
  x.outShift = (lapEnd(x) - x.outFrom + ALIGN - 1) & ~(ALIGN - 1);
  x.demand = x.rate;
  __atomic_store_n(&x.exit, (uint8_t)1, __ATOMIC_RELEASE);
  return true;
}

void manage(uint8_t m, sfz16_engine* eng) {
  State* st = __atomic_load_n(&_st, __ATOMIC_ACQUIRE);
  if (!st || m >= 4) return;
  sweep();                                                         // the notes since the last block took places too
  st->starved += eng->starved; eng->starved = 0;                  // voices that left for want of data
  const float most = share();
  float asked = 0;
  uint32_t taken = 0, leaving = 0;
  bool woken = false;
  for (Stream& x : st->streams) if (x.active) {
    taken++;
    if (_letGo(x)) woken = true;
    if (x.loop && !x.step && !x.exit && x.seen == x.seq && x.idle) x.demand = 0;    // its loop is all there
    if (x.leaving) leaving++; else asked += x.demand;
  }
  if (taken > st->mostStreams) st->mostStreams = taken;
  uint32_t without = asked > most / SHARE ? 1 : 0;                  // keys released together: their loops asked nothing any more
  for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
    sfz16_voice_state* v = &eng->voices[i];
    if (!v->active || st->of[m][i] >= 0) continue;
    const sfz16_sample* s = v->sample;
    if (!s || !s->source || !s->held || s->held >= s->frames || v->play_end + 1 < s->held) continue;
    if (sfz16_looping(v) && v->loop_end < s->held) continue;       // it goes round in memory
    const float step = (float)v->inc_int + (float)v->inc_frac * (1.0f / 4294967296.0f);
    if (v->releasing && v->env_inc < 0 && (float)v->ipos + v->env / -v->env_inc * step < (float)(s->held - 1)) continue;   // gone before
    Source* src = (Source*)s->source;
    const float pace = step * eng->host_sample_rate / 1000.0f, rate = pace * src->fileChannels * 2.0f;
    int k = -1;
    for (uint8_t r = 0; r < RINGS && k < 0; r++) if (!st->streams[r].active) k = r;
    const uint32_t from = v->ipos > s->held - 1 ? v->ipos : s->held - 1;
    const bool loop = sfz16_looping(v);
    const uint32_t again = v->loop_start > s->held - 1 ? v->loop_start : s->held - 1, lap = v->loop_end + 1 - again;
    const bool stays = loop && from <= again && lap <= RING_BYTES / frameBytes(src) - 2 * GUARD;
    if (k < 0 || (taken > leaving && asked + rate > most)) { without++; continue; }
    Stream& x = st->streams[k];
    __sync_synchronize();                                          // inactive first, then its fields, then the request
    x.engine = m; x.voice = (uint8_t)i; x.leaving = 0; x.v = v; x.source = src;
    x.age = v->age; x.demand = rate;
    x.loop = loop; x.exit = 0; x.again = again; x.loopStart = v->loop_start; x.loopEnd = v->loop_end;
    if (loop && v->loop_start < s->held) memcpy(x.seam, s->data + v->loop_start * s->channels, s->channels * 2u);
    x.step = stays ? 0 : (lap + ALIGN - 1) & ~(ALIGN - 1);
    x.from = from;
    x.end = v->play_end + 2 < s->frames ? v->play_end + 2 : s->frames;
    x.pace = pace > 0.001f ? pace : 0.001f; x.rate = rate;
    x.consumer = from; x.slack = from - v->ipos;
    x.peak = UINT32_MAX;
    __atomic_store_n(&x.seq, x.seq + 1, __ATOMIC_RELEASE);
    __atomic_store_n(&x.active, (uint8_t)1, __ATOMIC_RELEASE);
    st->of[m][i] = (int8_t)k;
    taken++; asked += rate; woken = true;
  }
  /* More than the card can bring: the quietest leave, one for each that waits. What they were about to play tells
   * how loud they are: a crash that has decayed goes before a soft note.
   * Never one still in its attack. */
  for (; without > leaving; leaving++) {
    Stream* least = nullptr; float level = 0;
    for (Stream& x : st->streams) {
      if (!x.active || x.leaving || x.peak == UINT32_MAX || (x.slack && !x.v->laps)) continue;
      const float l = (float)x.peak * x.v->env * x.v->amp;
      if (!least || l < level) { least = &x; level = l; }
    }
    if (!least) break;
    sfz16_fade(least->v, eng->host_sample_rate);
    least->leaving = 1;
    st->faded++;
  }
  if (woken && _reader) xTaskNotifyGive(_reader);
}

void fetch(void* engine, int voice, const sfz16_sample* s, uint32_t frame, sfz16_window* w) {
  State* st = _st;
  const uint32_t m = (uint32_t)(uintptr_t)engine;
  if (!st || m >= 4 || voice < 0 || voice >= SFZ16_MAX_VOICES) return;
  const int8_t k = st->of[m][voice];
  if (k < 0) return;
  Stream& x = st->streams[k];
  if (x.source != s->source) return;
  _letGo(x);
  const bool fresh = __atomic_load_n(&x.seen, __ATOMIC_ACQUIRE) == x.seq;
  const bool out = fresh && __atomic_load_n(&x.out, __ATOMIC_ACQUIRE);
  const uint32_t hi = fresh ? __atomic_load_n(&x.hi, __ATOMIC_ACQUIRE) : x.from;
  /* The stretch of the sound the voice is in: from `first` on, laid at `shift`, come as far as `come`. */
  uint32_t first = x.from, shift = 0, come = hi;
  if (x.loop) {
    const uint32_t after = x.source->tailFrom + x.source->tailFrames;    // the first frame the memory does not have
    const uint32_t beyond = out && (int32_t)(hi - x.outShift - after) > 0 ? hi - x.outShift : after;
    if (x.exit && frame + 1 >= x.loopEnd) {                         // its last frame, whose neighbour is what follows, and past it
      first = x.outFrom; shift = x.outShift; come = w->ready = beyond;
      if (frame + 1 < after || after >= s->frames) { w->data = x.source->tail; w->first = x.source->tailFrom; w->count = x.source->tailFrames; }
    } else {
      const uint32_t lap = !x.step ? 0 : x.exit ? x.exitLap : x.v->laps;
      shift = lap * x.step;
      if (lap) first = x.again;
      const int32_t of = (int32_t)(hi - shift - first);             // what has come of this lap, and of the next ones
      const uint32_t whole = x.loopEnd + (x.exit ? 0 : 1) - first, got = out ? whole : of < 0 ? 0 : (uint32_t)of < whole ? of : whole;
      come = first + got;
      w->ready = come;
      if (got == whole) {
        if (x.exit) w->ready = beyond;
        else if (!x.step) w->ready = UINT32_MAX;
        else {
          const int32_t more = (int32_t)(hi - shift - x.step - x.again);
          const uint32_t each = x.loopEnd + 1 - x.again, part = more > 0 ? more % x.step : 0;
          if (more > 0) w->ready += more / x.step * each + (part < each ? part : each);
        }
      }
    }
  } else w->ready = come;
  const uint32_t need = frame > first ? frame : first;
  x.slack = need - frame;
  __atomic_store_n(&x.consumer, need + shift, __ATOMIC_RELEASE);
  if (w->data || !fresh || frame < first || frame >= come) return;
  const uint32_t fb = frameBytes(x.source), cap = RING_BYTES / fb, at = inRing(x.source, frame + shift);
  const uint32_t back = at < frame - first ? at : frame - first, past = frame + (cap - at) + 1;
  w->first = frame - back;
  w->data = x.ring + (at - back) * fb;
  w->count = (past < come ? past : come) - w->first;
}

// ── any task ─────────────────────────────────────────────────────────────────

bool anyActive() {
  if (State* st = _st) for (Stream& x : st->streams) if (x.active) return true;
  return false;
}
uint32_t ringsBytes() { return _st ? RINGS_BYTES + (uint32_t)sizeof(State) : 0; }

String diagnostics() {
  State* st = _st;
  uint32_t n = 0; float asked = 0, least = 1e9f;
  if (st) for (Stream& x : st->streams) if (x.active) {
    n++; asked += x.demand;
    if (!x.idle) { const float l = leftMs(x); if (l < least) least = l; }
  }
  return String("{\"on\":") + (st ? "true" : "false") + ",\"voices\":" + String((unsigned)n) + ",\"rings\":" + String((unsigned)RINGS)
       + ",\"most\":" + String((unsigned)(st ? st->mostStreams : 0))
       + ",\"bandwidth_kbs\":" + String((unsigned)_bandwidth) + ",\"asked_kbs\":" + String((unsigned)asked) + ",\"share_kbs\":" + String((unsigned)(share() > 0 ? share() : 0))
       + ",\"least_ms\":" + String(least < 1e9f ? (int)least : -1)
       + ",\"faded\":" + String((unsigned)(st ? st->faded : 0)) + ",\"starved\":" + String((unsigned)(st ? st->starved : 0))
       + ",\"chunks\":" + String((unsigned)(st ? st->chunks : 0)) + ",\"worst_read_us\":" + String((unsigned)(st ? st->worstUs : 0))
       + ",\"read_errors\":" + String((unsigned)(st ? st->errors : 0)) + "}";
}

}  // namespace SfzStream
