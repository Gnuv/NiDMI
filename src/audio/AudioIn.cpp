#include "AudioIn.h"
#include "../hardware/Board.h"

#if NIDMI_BOARD_AMYBOARD
#include <Preferences.h>
#include <atomic>
#include "esp_heap_caps.h"
#include "../config/EcrituresDifferees.h"
#endif

namespace AudioIn {

#if NIDMI_BOARD_AMYBOARD
namespace {

constexpr const char* NVS_SPACE = "nidmi";
constexpr const char* NVS_KEY   = "audio_in";
constexpr uint32_t RING   = 2048;               // frames, a power of two (8 Ko of PSRAM)
constexpr uint32_t MASK   = RING - 1;
constexpr uint32_t CHUNK  = 240;                // frames read at once: two of the DMA's descriptors
constexpr uint32_t TARGET = CHUNK + 128;        // what the ring starts from: a read and a block
constexpr uint32_t CEILING   = TARGET + 2 * CHUNK; // past it, back to TARGET (the oldest dropped)

int8_t g_wanted = -1;                           // -1: not read yet
i2s_chan_handle_t g_rx = nullptr;
int16_t* g_ring = nullptr;                      // interleaved stereo, PSRAM
int32_t* g_chunk = nullptr;                     // one descriptor read from the DMA, PSRAM
uint32_t g_head = 0, g_tail = 0;                // free-running frame counters (audio task only)
bool g_primed = false;
std::atomic<bool> g_monitor{false};
std::atomic<uint32_t> g_underruns{0}, g_dropped{0}, g_pulls{0}, g_readErrors{0};
std::atomic<uint16_t> g_peakL{0}, g_peakR{0};   // since the last json(), int16 units

}  // namespace

bool wanted() {
  if (g_wanted < 0) {
    Preferences prefs;
    g_wanted = 0;
    if (prefs.begin(NVS_SPACE, true)) { g_wanted = prefs.getUChar(NVS_KEY, 0) ? 1 : 0; prefs.end(); }
  }
  return g_wanted == 1;
}

bool setWanted(bool on) {
  const bool was = wanted();
  g_wanted = on ? 1 : 0;
  Differe::nvsOctet(NVS_SPACE, NVS_KEY, on ? 1 : 0);   // at the silence (§157)
  return was != on;
}

void attach(i2s_chan_handle_t rx) {
  if (!g_ring) g_ring = (int16_t*)heap_caps_calloc(RING * 2, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!g_chunk) g_chunk = (int32_t*)heap_caps_malloc(CHUNK * 2 * sizeof(int32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!g_ring || !g_chunk) {
    Serial.println("[audio] entree audio : PSRAM insuffisante, entree ignoree");
    return;
  }
  g_head = g_tail = 0;
  g_primed = false;
  g_rx = rx;
}

void detach() { g_rx = nullptr; g_monitor = false; }

bool present() { return g_rx != nullptr; }

bool pull(float* l, float* r, size_t frames) {
  if (!g_rx) {
    memset(l, 0, frames * sizeof(float));
    memset(r, 0, frames * sizeof(float));
    return false;
  }
  g_pulls++;
  /* DRAIN THE DMA: whatever descriptors have arrived, never waiting (timeout 0). */
  for (int k = 0; k < 8; k++) {
    size_t got = 0;
    const esp_err_t e = i2s_channel_read(g_rx, g_chunk, CHUNK * 2 * sizeof(int32_t), &got, 0);
    if (e != ESP_OK && e != ESP_ERR_TIMEOUT) g_readErrors++;
    const uint32_t n = (uint32_t)(got / (2 * sizeof(int32_t)));
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t at = ((g_head + i) & MASK) * 2;
      g_ring[at]     = (int16_t)(g_chunk[i * 2] >> 16);       // shorepine: the top 16 bits
      g_ring[at + 1] = (int16_t)(g_chunk[i * 2 + 1] >> 16);
    }
    g_head += n;
    if (n < CHUNK) break;
  }
  uint32_t level = g_head - g_tail;
  if (level > CEILING) {                            // held up: the oldest go, the latency stays
    g_dropped += level - TARGET;
    g_tail = g_head - TARGET;
    level = TARGET;
  }
  if (!g_primed) {
    if (level < TARGET) {
      memset(l, 0, frames * sizeof(float));
      memset(r, 0, frames * sizeof(float));
      return false;
    }
    g_primed = true;
  }
  constexpr float K = 1.0f / 32768.0f;
  const uint32_t take = level < frames ? level : (uint32_t)frames;
  uint16_t pl = 0, pr = 0;
  for (uint32_t i = 0; i < take; i++) {
    const uint32_t at = ((g_tail + i) & MASK) * 2;
    const int16_t a = g_ring[at], b = g_ring[at + 1];
    l[i] = a * K; r[i] = b * K;
    const uint16_t aa = a < 0 ? (uint16_t)(-(int32_t)a) : (uint16_t)a;
    const uint16_t bb = b < 0 ? (uint16_t)(-(int32_t)b) : (uint16_t)b;
    if (aa > pl) pl = aa;
    if (bb > pr) pr = bb;
  }
  g_tail += take;
  if (take < frames) {                           // short: silence for the rest, primed again
    memset(l + take, 0, (frames - take) * sizeof(float));
    memset(r + take, 0, (frames - take) * sizeof(float));
    g_underruns++;
    g_primed = false;
  }
  if (pl > g_peakL.load(std::memory_order_relaxed)) g_peakL = pl;
  if (pr > g_peakR.load(std::memory_order_relaxed)) g_peakR = pr;
  return take > 0;
}

void setMonitor(bool on) { g_monitor = on && g_rx; }
bool monitor() { return g_monitor; }

String json() {
  const uint16_t pl = g_peakL.exchange(0), pr = g_peakR.exchange(0);
  String j = "{\"present\":";
  j += g_rx ? "true" : "false";
  j += ",\"wanted\":"; j += wanted() ? "true" : "false";
  j += ",\"monitor\":"; j += g_monitor ? "true" : "false";
  j += ",\"in_gpio\":" + String(Board::I2S_DIN);
  j += ",\"peak_l\":" + String(pl / 32768.0f, 4) + ",\"peak_r\":" + String(pr / 32768.0f, 4);
  j += ",\"underruns\":" + String(g_underruns.load()) + ",\"dropped\":" + String(g_dropped.load());
  j += ",\"read_errors\":" + String(g_readErrors.load()) + ",\"pulls\":" + String(g_pulls.load());
  j += ",\"latency_frames\":" + String(TARGET) + "}";
  return j;
}

#else   // not the AMYboard: no audio input

bool wanted() { return false; }
bool setWanted(bool) { return false; }
void attach(i2s_chan_handle_t) {}
void detach() {}
bool present() { return false; }
bool pull(float* l, float* r, size_t frames) {
  memset(l, 0, frames * sizeof(float));
  memset(r, 0, frames * sizeof(float));
  return false;
}
void setMonitor(bool) {}
bool monitor() { return false; }
String json() { return "{\"present\":false,\"wanted\":false}"; }

#endif

}  // namespace AudioIn
