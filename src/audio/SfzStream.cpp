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
  char             path[1];
};

namespace {

constexpr uint32_t CHUNK = 8192;                // read in one go: 3.3 ms at 40 MHz
constexpr uint32_t GUARD = 8;                   // frames kept behind the voice
constexpr uint32_t FIRST_GUESS = 800;           // bytes per ms, until a read was timed
constexpr float    SHARE = 0.85f;               // of the bandwidth measured, less what the clips of the play lists take
constexpr uint32_t TIGHT_MS = 60;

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
  volatile uint32_t  consumer;                  // the first frame the voice still needs
  // the reader's
  volatile uint32_t  seen, lo, hi;              // [lo, hi) has come, for the request `seen`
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
inline uint32_t place(const Source* s, uint32_t frame) {
  const uint32_t bias = s->channels == s->fileChannels ? (s->dataOffset & 508u) : 0u;
  return (frame + bias / frameBytes(s)) % (RING_BYTES / frameBytes(s));
}

float share() { return (_bandwidth > 0 ? (float)_bandwidth : (float)FIRST_GUESS) * SHARE - (float)SdStream::askedKbs(); }

float leftMs(const Stream& x) {
  const uint32_t hi = x.seen == x.seq ? x.hi : x.from, at = x.consumer;
  return hi > at ? (float)(hi - at) / x.pace : 0.0f;
}

/* One chunk for `x`. Under the lock. False: nothing to do for it now. */
bool _fill(Stream& x) {
  const uint32_t s = __atomic_load_n(&x.seq, __ATOMIC_ACQUIRE);
  Source* src = x.source;
  const uint32_t from = x.from, end = x.end;
  __sync_synchronize();
  if (!x.active || !src || x.seq != s) return false;
  if (x.seen != s) {
    x.lo = from; x.hi = from; x.peak = UINT32_MAX; x.retryAt = 0;
    __atomic_store_n(&x.seen, s, __ATOMIC_RELEASE);
  }
  const uint32_t hi = x.hi, fb = frameBytes(src), cap = RING_BYTES / fb;
  if (hi >= end || !src->map) return false;
  if (x.retryAt && (int32_t)(millis() - x.retryAt) < 0) return false;
  const uint32_t at = place(src, hi), fileFrame = src->fileChannels * 2u;
  const uint32_t offset = src->dataOffset + hi * fileFrame;
  uint32_t n = (CHUNK - (offset & 511u)) / fileFrame;
  if (n > end - hi) n = end - hi;
  if (n > cap - at) n = cap - at;
  const uint32_t base = x.consumer > from ? x.consumer : from;
  if (hi + n > base + cap - GUARD) return false;                   // no room for it yet
  const bool fold = src->channels < src->fileChannels;
  int16_t* dst = (int16_t*)(x.ring + at * fb);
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
  uint32_t peak = 0;
  for (uint32_t i = 0; i < n * src->channels; i += 15) { const uint32_t a = (uint32_t)abs((int)dst[i]); if (a > peak) peak = a; }
  x.peak = peak;
  x.retryAt = 0;
  _st->chunks++;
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
    if (State* st = _st) for (Stream& x : st->streams) if (x.active && x.consumer < x.end && x.hi < x.end && leftMs(x) < TIGHT_MS) tight = true;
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
    /* its voice ended, or its place was taken by a note: another sound, or the same from its beginning */
    if (x.active && x.v->active && x.v->sample->source == x.source && x.v->ipos >= x.consumer) continue;
    if (x.active) x.active = 0;
    if (of == (int8_t)i) of = -1;
  }
}

void manage(uint8_t m, sfz16_engine* eng) {
  State* st = __atomic_load_n(&_st, __ATOMIC_ACQUIRE);
  if (!st || m >= 4) return;
  sweep();                                                         // the notes since the last block took places too
  st->starved += eng->starved; eng->starved = 0;                  // voices that left for want of data
  const float most = share();
  float asked = 0;
  uint32_t taken = 0, leaving = 0;
  for (Stream& x : st->streams) if (x.active) {
    taken++;
    if (x.leaving) leaving++; else asked += x.rate;
  }
  if (taken > st->mostStreams) st->mostStreams = taken;
  uint32_t without = 0;
  bool woken = false;
  for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
    sfz16_voice_state* v = &eng->voices[i];
    if (!v->active || st->of[m][i] >= 0) continue;
    const sfz16_sample* s = v->sample;
    if (!s || !s->source || !s->held || s->held >= s->frames || v->play_end + 1 < s->held) continue;
    const float step = (float)v->inc_int + (float)v->inc_frac * (1.0f / 4294967296.0f);
    if (v->releasing && v->env_inc < 0 && (float)v->ipos + v->env / -v->env_inc * step < (float)(s->held - 1)) continue;   // gone before
    Source* src = (Source*)s->source;
    const float pace = step * eng->host_sample_rate / 1000.0f, rate = pace * src->fileChannels * 2.0f;
    int k = -1;
    for (uint8_t r = 0; r < RINGS && k < 0; r++) if (!st->streams[r].active) k = r;
    if (k < 0 || (taken > leaving && asked + rate > most)) { without++; continue; }
    Stream& x = st->streams[k];
    __sync_synchronize();                                          // inactive first, then its fields, then the request
    x.engine = m; x.voice = (uint8_t)i; x.leaving = 0; x.v = v; x.source = src;
    x.from = v->ipos > s->held - 1 ? v->ipos : s->held - 1;
    x.end = v->play_end + 2 < s->frames ? v->play_end + 2 : s->frames;
    x.pace = pace > 0.001f ? pace : 0.001f; x.rate = rate;
    x.consumer = v->ipos;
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
      if (!x.active || x.leaving || x.peak == UINT32_MAX || x.consumer < x.from) continue;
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
  x.consumer = frame;
  if (__atomic_load_n(&x.seen, __ATOMIC_ACQUIRE) != x.seq) return;
  const uint32_t hi = __atomic_load_n(&x.hi, __ATOMIC_ACQUIRE), lo = x.lo;
  w->ready = hi;
  if (frame < lo || frame >= hi) return;
  const uint32_t fb = frameBytes(x.source), cap = RING_BYTES / fb, at = place(x.source, frame);
  const uint32_t back = at < frame - lo ? at : frame - lo, past = frame + (cap - at) + 1;
  w->first = frame - back;
  w->data = x.ring + (at - back) * fb;
  w->count = (past < hi ? past : hi) - w->first;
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
    n++; asked += x.rate;
    if (x.hi < x.end) { const float l = leftMs(x); if (l < least) least = l; }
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
