#include "CvIo.h"
#include "Board.h"

#if NIDMI_BOARD_AMYBOARD
#include <Wire.h>
#include <atomic>
#include <math.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

namespace CvIo {

#if NIDMI_BOARD_AMYBOARD
namespace {

constexpr uint32_t STACK_BYTES = 3072;
constexpr uint8_t  PRIORITY    = 20;          // the sensors' (CLAUDE.md: capteurs 20); it sleeps
/* One channel per wake: read the conversion started at the previous wake, start the other channel.
 * Two I2C transactions, never a poll. Arduino's I2C driver keeps the CPU for the whole bus time
 * (~130 µs a transaction, measured: the first version — start, sleep, poll, read, both channels
 * every 4 ms — took 20 % of core 0 at priority 20, above MIDI). Now ~5 %: each input at 100 Hz. */
constexpr TickType_t PERIOD    = pdMS_TO_TICKS(5);
constexpr float    MOVE_V      = 0.012f;      // ~1,5 LSB of the ADC: what publishes a reading

// ADS1015 — single shot, 3 300 SPS, PGA ±2,048 V, comparator off (shorepine's config word).
constexpr uint8_t  ADS_CONVERT = 0x00, ADS_CONFIG = 0x01;
constexpr uint16_t ADS_WORD = 0x8000 /*start*/ | 0x4000 /*single, ch 0*/ | 0x0400 /*±2,048 V*/
                            | 0x0100 /*single shot*/ | 0x00E0 /*3 300 SPS*/ | 0x0003 /*no comparator*/;
constexpr float    RAW_MINUS5 = 10064.0f, RAW_PLUS5 = 30096.0f;
// GP8413
constexpr uint8_t  DAC_RANGE = 0x01, DAC_RANGE_10V = 0x11, DAC_OUT[2] = {0x02, 0x04};

bool g_in = false, g_out = false;
TaskHandle_t g_task = nullptr;
StaticTask_t g_tcb;
std::atomic<float> g_volts[2] = {{0.0f}, {0.0f}};
std::atomic<uint16_t> g_raw[2] = {{0}, {0}};
float g_published[2] = {NAN, NAN};             // the loop's
std::atomic<float> g_outV[2] = {{0.0f}, {0.0f}};
std::atomic<bool> g_outDirty[2] = {{true}, {true}};
std::atomic<bool> g_outChanged[2] = {{true}, {true}};
std::atomic<uint32_t> g_reads{0}, g_errors{0}, g_dacWrites{0}, g_dacErrors{0};

bool adsWrite(uint8_t reg, uint16_t v) {
  Wire.beginTransmission(Board::ADS1015_ADDR);
  Wire.write(reg); Wire.write((uint8_t)(v >> 8)); Wire.write((uint8_t)v);
  return Wire.endTransmission() == 0;
}

bool adsRead(uint8_t reg, uint16_t& v) {
  Wire.beginTransmission(Board::ADS1015_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;   // repeated START, as shorepine's
  if (Wire.requestFrom((int)Board::ADS1015_ADDR, 2) != 2) return false;
  const uint8_t hi = Wire.read(), lo = Wire.read();
  v = (uint16_t)((hi << 8) | lo);
  return true;
}

bool start(uint8_t ch) { return adsWrite(ADS_CONFIG, (uint16_t)(ADS_WORD | ((uint16_t)ch << 12))); }

/* A conversion takes 303 µs at 3 300 SPS; it was started a period (5 ms) ago. */
bool readConversion(uint16_t& raw) { return adsRead(ADS_CONVERT, raw); }

bool dacWrite(uint8_t ch, float volts) {
  int32_t code = (int32_t)lroundf((volts + 10.0f) / 20.0f * 32768.0f);
  code = code < 0 ? 0 : (code > 0x7FFF ? 0x7FFF : code);
  Wire.beginTransmission(Board::GP8413_ADDR);
  Wire.write(DAC_OUT[ch]); Wire.write((uint8_t)(code & 0xFF)); Wire.write((uint8_t)(code >> 8));
  return Wire.endTransmission() == 0;
}

void serveOutputs() {
  if (!g_out) return;
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (!g_outDirty[ch].exchange(false)) continue;
    if (dacWrite(ch, g_outV[ch].load())) g_dacWrites++; else g_dacErrors++;
  }
}

void task(void*) {
  TickType_t last = xTaskGetTickCount();
  uint8_t ch = 0;
  bool started = g_in && start(ch);
  for (;;) {
    serveOutputs();
    if (g_in && xTaskGetTickCount() - last >= PERIOD) {
      last = xTaskGetTickCount();
      uint16_t raw = 0;
      if (started && readConversion(raw)) {
        g_raw[ch] = raw;
        g_volts[ch] = ((float)(int16_t)raw - RAW_MINUS5) / (RAW_PLUS5 - RAW_MINUS5) * 10.0f - 5.0f;
        g_reads++;
      } else {
        g_errors++;
      }
      ch ^= 1;
      started = start(ch);
    }
    /* Woken early by setOutput (its write, then back to sleep); else the next reading. */
    const TickType_t el = xTaskGetTickCount() - last;
    ulTaskNotifyTake(pdTRUE, !g_in ? portMAX_DELAY : (el >= PERIOD ? 0 : PERIOD - el));
  }
}

bool probe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

}  // namespace

void begin() {
  if (g_task) return;
  Wire.begin(Board::CODEC_I2C_SDA, Board::CODEC_I2C_SCL, 400000);   // already open: nothing
  g_in = probe(Board::ADS1015_ADDR);
  g_out = probe(Board::GP8413_ADDR);
  if (g_out) {
    /* THE RANGE, every start: the v1.5 batch powers up at half scale (shorepine, init_gp8413). */
    Wire.beginTransmission(Board::GP8413_ADDR);
    Wire.write(DAC_RANGE); Wire.write(DAC_RANGE_10V);
    if (Wire.endTransmission() != 0) g_dacErrors++;
  }
  if (!g_in && !g_out) {
    Serial.println("[cv] ni ADS1015 (0x48) ni GP8413 (0x58) sur le bus I2C : pas de CV");
    return;
  }
  /* PSRAM stack: nothing it runs touches the flash (the I2C bus, atomics). */
  StackType_t* stack = (StackType_t*)heap_caps_malloc(STACK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  g_task = stack ? xTaskCreateStaticPinnedToCore(task, "cv", STACK_BYTES, nullptr, PRIORITY, stack, &g_tcb, 0) : nullptr;
  if (!g_task) {
    Serial.println("[cv] memoire insuffisante : pas de CV");
    g_in = g_out = false;
    return;
  }
  Serial.printf("[cv] entrees %s, sorties %s\n", g_in ? "ADS1015" : "absentes", g_out ? "GP8413 (0 V)" : "absentes");
}

bool inputsPresent() { return g_in; }
bool outputsPresent() { return g_out; }

float input(uint8_t ch) { return ch < 2 ? g_volts[ch].load() : 0.0f; }

bool takeInput(uint8_t ch, float& volts) {
  if (!g_in || ch >= 2 || !g_reads.load()) return false;
  const float v = g_volts[ch].load();
  if (!isnan(g_published[ch]) && fabsf(v - g_published[ch]) < MOVE_V) return false;
  g_published[ch] = v;
  volts = v;
  return true;
}

void setOutput(uint8_t ch, float volts) {
  if (ch >= 2 || isnan(volts)) return;
  volts = volts < -10.0f ? -10.0f : (volts > 10.0f ? 10.0f : volts);
  if (g_outV[ch].exchange(volts) == volts) return;
  g_outDirty[ch] = true;
  g_outChanged[ch] = true;
  if (g_task) xTaskNotifyGive(g_task);
}

float output(uint8_t ch) { return ch < 2 ? g_outV[ch].load() : 0.0f; }

bool takeOutput(uint8_t ch, float& volts) {
  if (!g_out || ch >= 2 || !g_outChanged[ch].exchange(false)) return false;
  volts = g_outV[ch].load();
  return true;
}

String json() {
  String j = "{\"inputs\":";
  j += g_in ? "true" : "false";
  j += ",\"outputs\":"; j += g_out ? "true" : "false";
  j += ",\"in\":[" + String(g_volts[0].load(), 3) + "," + String(g_volts[1].load(), 3) + "]";
  j += ",\"raw\":[" + String((int16_t)g_raw[0].load()) + "," + String((int16_t)g_raw[1].load()) + "]";
  j += ",\"out\":[" + String(g_outV[0].load(), 3) + "," + String(g_outV[1].load(), 3) + "]";
  j += ",\"reads\":" + String(g_reads.load()) + ",\"errors\":" + String(g_errors.load());
  j += ",\"dac_writes\":" + String(g_dacWrites.load()) + ",\"dac_errors\":" + String(g_dacErrors.load()) + "}";
  return j;
}

#else   // not the AMYboard: no CV

void begin() {}
bool inputsPresent() { return false; }
bool outputsPresent() { return false; }
float input(uint8_t) { return 0.0f; }
bool takeInput(uint8_t, float&) { return false; }
void setOutput(uint8_t, float) {}
float output(uint8_t) { return 0.0f; }
bool takeOutput(uint8_t, float&) { return false; }
String json() { return "{\"inputs\":false,\"outputs\":false}"; }

#endif

}  // namespace CvIo
