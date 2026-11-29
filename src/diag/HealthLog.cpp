// src/diag/HealthLog.cpp — the card's health, kept in time (MESURES §362). See HealthLog.h.
#include "HealthLog.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "audio/AudioEngine.h"
#include "diag/SurveillantFlash.h"
#include "server/ServerCore.h"
#include "config/Live.h"
#include <mbedtls/base64.h>

extern "C" unsigned short nidmi_sante();
extern volatile uint32_t g_gigueMidiRetards;

volatile uint32_t g_healthMidiWorstUs = 0;

namespace HealthLog {
namespace {

/* Three rings, one per resolution: the 1 s one over 10 min, 10 s over 1 h, 1 min over 24 h. */
struct Ring {
  Sample*  s = nullptr;
  uint16_t cap = 0, head = 0, count = 0;   // head: the next place; count: how many kept
  uint16_t step = 1;                       // seconds a sample covers
  uint32_t newestMs = 0;                   // the uptime at the newest sample
  void push(const Sample& x, uint32_t ms) {
    s[head] = x; head = (head + 1) % cap; if (count < cap) count++; newestMs = ms;
  }
};
Ring r1, r10, r60;

/* A merge of seconds into a 10 s or 1 min sample: means of the means, worst of the worsts, sums
 * of the counts, the least memory seen, every flag. */
struct Merge {
  uint32_t c0 = 0, c1 = 0, n = 0;
  Sample   m{};
  void add(const Sample& x) {
    if (!n) { m = x; m.c0 = m.c1 = 0; }
    c0 += x.c0; c1 += x.c1; n++;
    m.c0p = max(m.c0p, x.c0p); m.c1p = max(m.c1p, x.c1p);
    m.audio = max(m.audio, x.audio); m.render = max(m.render, x.render);
    m.midiUs = max(m.midiUs, x.midiUs);
    if (n > 1) {
      m.late = (uint8_t)min(255, m.late + x.late); m.flashLate = (uint8_t)min(255, m.flashLate + x.flashLate);
      m.midiLate = (uint8_t)min(255, m.midiLate + x.midiLate);
      m.heapLargest = min(m.heapLargest, x.heapLargest); m.psramKb = min(m.psramKb, x.psramKb);
      m.flags |= x.flags; m.health |= x.health;
    }
  }
  Sample take() { Sample o = m; o.c0 = n ? c0 / n : 0; o.c1 = n ? c1 / n : 0; *this = Merge(); return o; }
};
Merge m10, m60;
static_assert(sizeof(Sample) == 20, "the app reads 20-byte samples (health-view.js)");

uint32_t nextSecondMs = 0, nextWindowUs = 0, secondUs = 0, windowUs = 0;
uint32_t idleS[2] = {0, 0}, idleW[2] = {0, 0};
uint8_t  peak[2] = {0, 0};
uint32_t lastLate = 0, lastFlashLate = 0, lastMidiLate = 0, lastFlash = 0;
uint32_t tickWorstUs = 0;
uint64_t tickSumUs = 0;                  // the once-a-second part, summed: its mean is its cost
uint32_t tickCount = 0;
uint32_t nextHeapMs = 0;                 // the heap walk: each second when watched, every 10 s otherwise
bool     started = false;

bool alloc() {
  if (r1.s) return true;
  auto mk = [](Ring& r, uint16_t cap, uint16_t step) {
    r.s = (Sample*)heap_caps_calloc(cap, sizeof(Sample), MALLOC_CAP_SPIRAM);
    r.cap = cap; r.step = step;
    return r.s != nullptr;
  };
  return mk(r1, 600, 1) && mk(r10, 360, 10) && mk(r60, 1440, 60);
}

inline uint8_t pct(uint32_t part, uint32_t whole) {
  if (!whole) return 0;
  const uint32_t p = (uint32_t)((uint64_t)part * 100 / whole);
  return p > 255 ? 255 : (uint8_t)p;
}
inline uint8_t load(uint32_t idleDelta, uint32_t dtUs) {
  if (!dtUs) return 0;
  const int l = 100 - (int)((uint64_t)idleDelta * 100 / dtUs);
  return l < 0 ? 0 : (l > 100 ? 100 : (uint8_t)l);
}
inline uint32_t idle(int core) { return (uint32_t)ulTaskGetIdleRunTimeCounterForCore(core); }

void announce(const Sample& x, uint32_t uptimeS) {
  char f[120];
  snprintf(f, sizeof f, "NIDMI_HEALTH:%lu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
           (unsigned long)uptimeS, x.c0, x.c1, x.c0p, x.c1p, x.audio, x.render, x.late, x.flashLate,
           x.midiUs, x.midiLate, x.flags, x.heapLargest, x.psramKb, x.health);
  nidmi_ws_envoyer_aux_abonnes(NIDMI_ABO_HEALTH, f);
}

}  // namespace

void tick() {
  /* LOCKED (§363): a concert keeps nothing — not a counter read — unless the rehearsal option keeps a
   * light history. Unlocked again, the history starts anew: its samples are contiguous in time (the app
   * dates them back from the newest), and a gap of an hour would set the past an hour wrong. */
  const bool locked = Live::verrouille();
  if (locked && !Live::rehearsal()) {
    if (started) { started = false; r1.count = r10.count = r60.count = 0; r1.head = r10.head = r60.head = 0; m10 = Merge(); m60 = Merge(); }
    return;
  }
  const uint32_t t0 = micros();
  if (!started) {
    if (!alloc()) return;
    started = true;
    secondUs = windowUs = t0;
    idleS[0] = idleW[0] = idle(0); idleS[1] = idleW[1] = idle(1);
    nextWindowUs = t0 + 100000; nextSecondMs = millis() + 1000;
    uint32_t b, late, fl; AudioEngine::compteursSon(b, late, fl);
    lastLate = late - fl; lastFlashLate = fl; lastMidiLate = g_gigueMidiRetards;
    lastFlash = SurveillantFlash::cyclesSinceBoot();
    return;
  }
  // The peaks: each core's load over 100 ms windows, the worst of the second.
  if ((int32_t)(t0 - nextWindowUs) >= 0) {
    const uint32_t dt = t0 - windowUs;
    for (int c = 0; c < 2; c++) {
      const uint32_t i = idle(c);
      peak[c] = max(peak[c], load(i - idleW[c], dt));
      idleW[c] = i;
    }
    windowUs = t0; nextWindowUs = t0 + 100000;
  }
  const uint32_t nowMs = millis();
  if ((int32_t)(nowMs - nextSecondMs) < 0) return;
  const bool lateTick = (int32_t)(nowMs - nextSecondMs) > 500;   // the loop was held: the sample says so
  nextSecondMs = nowMs + 1000;

  Sample x{};
  const uint32_t dt = t0 - secondUs;
  for (int c = 0; c < 2; c++) {
    const uint32_t i = idle(c);
    const uint8_t l = load(i - idleS[c], dt);
    (c ? x.c1 : x.c0) = l;
    (c ? x.c1p : x.c0p) = max(peak[c], l);
    idleS[c] = i; peak[c] = 0;
  }
  secondUs = t0;
  uint32_t roundUs = 0, renderUs = 0, blockUs = 0;
  AudioEngine::worstBlockForHealth(roundUs, renderUs, blockUs);
  x.audio = pct(roundUs, AudioEngine::LATE_BLOCK_MS * 1000u);
  x.render = pct(renderUs, blockUs);
  uint32_t b, late, fl; AudioEngine::compteursSon(b, late, fl);
  const uint32_t audible = late - fl;
  x.late = (uint8_t)min<uint32_t>(255, audible - lastLate); lastLate = audible;
  x.flashLate = (uint8_t)min<uint32_t>(255, fl - lastFlashLate); lastFlashLate = fl;
  const uint32_t mu = g_healthMidiWorstUs; g_healthMidiWorstUs = 0;
  x.midiUs = (uint16_t)min<uint32_t>(65535, mu);
  const uint32_t ml = g_gigueMidiRetards;   // reset by /api/diag/gigue?raz: a count below the last is new
  x.midiLate = (uint8_t)min<uint32_t>(255, ml >= lastMidiLate ? ml - lastMidiLate : ml); lastMidiLate = ml;
  const uint32_t flash = SurveillantFlash::cyclesSinceBoot();
  if ((uint64_t)(flash - lastFlash) > 5000ull * getCpuFrequencyMhz()) x.flags |= 1;
  lastFlash = flash;
  if (lateTick) x.flags |= 2;
  /* The largest internal block is a WALK of the heap, under its lock: each second only for a tab that
   * watches, every 10 s otherwise, never locked (a rehearsal's history goes without it). 0xFFFF: not
   * measured — a merge's minimum ignores it, the app draws nothing there. */
  const bool watched = nidmi_ws_abonne(NIDMI_ABO_HEALTH);
  if (!locked && (watched || (int32_t)(nowMs - nextHeapMs) >= 0)) {
    x.heapLargest = (uint16_t)min<size_t>(65534, heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    nextHeapMs = nowMs + 10000;
  } else {
    x.heapLargest = 0xFFFF;
  }
  x.psramKb = (uint16_t)min<size_t>(65535, heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
  x.health = nidmi_sante();

  r1.push(x, nowMs);
  m10.add(x); m60.add(x);
  if (m10.n >= 10) r10.push(m10.take(), nowMs);
  if (m60.n >= 60) r60.push(m60.take(), nowMs);
  if (watched) announce(x, nowMs / 1000);

  /* Wall time, preemption included (the loop is under the audio on core 1): the worst says the worst
   * wait, the MEAN says what the tick itself costs. */
  const uint32_t took = micros() - t0;
  if (took > tickWorstUs) tickWorstUs = took;
  tickSumUs += took; tickCount++;
}

bool json(const String& range, char*& text, size_t& len) {
  if (!started) return false;
  const uint32_t t0 = micros();
  const uint32_t up = millis();
  const Ring* r = &r1;
  uint16_t want = 60;
  if (range == "10m") want = 600;
  else if (range == "1h") { r = &r10; want = 360; }
  else if (range == "boot") {
    // The finest ring that holds the whole life, 24 h at most.
    if (up <= 600000u) { r = &r1; want = 600; } else if (up <= 3600000u) { r = &r10; want = 360; } else { r = &r60; want = 1440; }
  }
  const uint16_t n = min(want, r->count);
  /* The samples as they are kept, 20 bytes each, little-endian, in base64 — not n × 14 numbers
   * printed: printing 600 rows (8 400 conversions, 25 KB) on the web server's turn made an audio
   * block late now and then while a cue played (§362). A copy and an encoding cost nearly nothing. */
  const size_t raw = (size_t)n * sizeof(Sample);
  Sample* flat = (Sample*)heap_caps_malloc(raw ? raw : 1, MALLOC_CAP_SPIRAM);
  if (!flat) return false;
  for (uint16_t k = 0; k < n; k++) flat[k] = r->s[(r->head + r->cap - n + k) % r->cap];
  size_t b64 = 0;
  mbedtls_base64_encode(nullptr, 0, &b64, (const unsigned char*)flat, raw);
  const size_t cap = 400 + b64;
  text = (char*)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  if (!text) { heap_caps_free(flat); return false; }
  size_t at = snprintf(text, cap,
      "{\"range\":\"%s\",\"step\":%u,\"n\":%u,\"uptime_ms\":%lu,\"newest_ms\":%lu,\"tick_worst_us\":%lu,\"tick_mean_us\":%lu,"
      "\"late_ms\":%lu,\"sample_bytes\":%u,\"samples\":\"",
      range.c_str(), r->step, n, (unsigned long)up, (unsigned long)r->newestMs, (unsigned long)tickWorstUs,
      (unsigned long)(tickCount ? tickSumUs / tickCount : 0),
      (unsigned long)AudioEngine::LATE_BLOCK_MS, (unsigned)sizeof(Sample));
  size_t wrote = 0;
  mbedtls_base64_encode((unsigned char*)text + at, cap - at, &wrote, (const unsigned char*)flat, raw);
  heap_caps_free(flat);
  at += wrote;
  at += snprintf(text + at, cap - at, "\",\"build_us\":%lu}", (unsigned long)(micros() - t0));
  len = at;
  return true;
}

}  // namespace HealthLog
