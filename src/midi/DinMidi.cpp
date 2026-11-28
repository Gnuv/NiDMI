#include "DinMidi.h"
#include "../hardware/Board.h"

#if NIDMI_BOARD_AMYBOARD
#include <Preferences.h>
#include <atomic>
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "../network/UsbMidiManager.h"
#include "../config/EcrituresDifferees.h"
#include "../diag/Activite.h"
#endif

namespace DinMidi {

#if NIDMI_BOARD_AMYBOARD
namespace {

constexpr uart_port_t PORT     = UART_NUM_1;
constexpr int  RX_BUFFER       = 512;    // the driver's ring (internal RAM): > the 128-byte FIFO
constexpr UBaseType_t TX_QUEUE = 1024;   // ~1 s of the line, in PSRAM
constexpr uint32_t STACK_BYTES = 3072;
constexpr const char* NVS_SPACE = "nidmi";
constexpr const char* NVS_KEY   = "midi_trs";

bool g_present = false;
char g_type = 'A';
QueueHandle_t g_events = nullptr;        // the UART driver's
QueueHandle_t g_tx = nullptr;
StaticQueue_t g_txStruct;
StaticTask_t g_rxTcb, g_txTcb;
std::atomic<uint32_t> g_rxMessages{0}, g_txMessages{0}, g_txLost{0}, g_rxErrors{0}, g_rxWaits{0};

int outPin(char t) { return t == 'B' ? Board::MIDI_OUT_B : Board::MIDI_OUT_A; }

/* The output on its leg, the other held high (MIDI idle): shorepine's amyboard_set_midi_out(). */
void routeOutput(char t) {
  const int pin = outPin(t), other = outPin(t == 'B' ? 'A' : 'B');
  uart_wait_tx_done(PORT, pdMS_TO_TICKS(20));
  uart_set_pin(PORT, pin, Board::MIDI_IN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  gpio_reset_pin((gpio_num_t)other);
  gpio_set_direction((gpio_num_t)other, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t)other, 1);
}

/* ── IN: bytes → USB-MIDI packets of cable 1 ─────────────────────────────── */
struct Parser {
  uint8_t status = 0, data[2] = {0, 0}, have = 0;
  bool sysex = false;
};

uint8_t dataLength(uint8_t status) {
  const uint8_t hi = status & 0xF0;
  return (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
}

/* A packet into the USB input's queue; waits (never drops) while the USB's reserve is all
 * that is left: the UART's ring holds the bytes meanwhile. */
void hand(uint32_t packet) {
  bool waited = false;
  while (!UsbMidiManager::injectFromDin(packet)) {
    if (!waited) { g_rxWaits++; waited = true; }
    vTaskDelay(1);
  }
  g_rxMessages++;
}

uint32_t packetOf(uint8_t cin, uint8_t b0, uint8_t b1, uint8_t b2) {
  const uint8_t head = (uint8_t)((1u << 4) | (cin & 0x0F));   // cable 1: the TRS
  return (uint32_t)head | ((uint32_t)b0 << 8) | ((uint32_t)b1 << 16) | ((uint32_t)b2 << 24);
}

void feed(Parser& p, uint8_t b) {
  if (b >= 0xF8) {                         // real time: anywhere, even between two data bytes
    hand(packetOf(0xF, b, 0, 0));
    return;
  }
  if (b == 0xF0) { p.sysex = true; p.status = 0; return; }
  if (b == 0xF7) { p.sysex = false; return; }
  if (b & 0x80) {
    p.sysex = false;
    if (b >= 0xF0) { p.status = 0; return; }   // system common: not routed (nor running status)
    p.status = b; p.have = 0;
    return;
  }
  if (p.sysex || !p.status) return;            // a data byte with no status: dropped by MIDI itself
  p.data[p.have++] = b;
  if (p.have < dataLength(p.status)) return;
  hand(packetOf(p.status >> 4, p.status, p.data[0], p.have > 1 ? p.data[1] : 0));
  p.have = 0;                                   // running status: the same status goes on
}

void rxTask(void*) {
  Parser parser;
  uint8_t buf[64];
  uart_event_t ev;
  for (;;) {
    if (xQueueReceive(g_events, &ev, portMAX_DELAY) != pdTRUE) continue;
    switch (ev.type) {
      case UART_DATA: {
        size_t left = ev.size;
        while (left) {
          const int n = uart_read_bytes(PORT, buf, left < sizeof buf ? left : sizeof buf, 0);
          if (n <= 0) break;
          for (int i = 0; i < n; i++) feed(parser, buf[i]);
          left -= (size_t)n;
        }
        Activite::noter(Activite::MIDI_DIN);
        break;
      }
      case UART_FIFO_OVF:
      case UART_BUFFER_FULL:                   // never seen: the task reads as soon as bytes come
        g_rxErrors++;
        uart_flush_input(PORT);
        xQueueReset(g_events);
        parser = Parser{};
        break;
      case UART_FRAME_ERR:
      case UART_PARITY_ERR:
        g_rxErrors++;
        break;
      default:
        break;
    }
  }
}

/* ── OUT ─────────────────────────────────────────────────────────────────── */
void txTask(void*) {
  uint32_t m;
  for (;;) {
    if (xQueueReceive(g_tx, &m, portMAX_DELAY) != pdTRUE) continue;
    const uint8_t n = (uint8_t)(m >> 24), b[3] = {(uint8_t)m, (uint8_t)(m >> 8), (uint8_t)(m >> 16)};
    uart_write_bytes(PORT, (const char*)b, n);   // no TX ring: waits for the FIFO, at the line's pace
    g_txMessages++;
  }
}

bool startTask(TaskFunction_t fn, const char* name, StaticTask_t* tcb) {
  /* PSRAM stacks: nothing these tasks run touches the flash (the UART, a queue). Core 0,
   * beside MidiTask (19): not the USB controller's core, nothing here writes to it. */
  StackType_t* stack = (StackType_t*)heap_caps_malloc(STACK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return stack && xTaskCreateStaticPinnedToCore(fn, name, STACK_BYTES, nullptr, 19, stack, tcb, 0);
}

}  // namespace

void begin() {
  if (g_present) return;
  Preferences prefs;
  if (prefs.begin(NVS_SPACE, true)) {
    const uint8_t t = prefs.getUChar(NVS_KEY, 'A');
    g_type = t == 'B' ? 'B' : 'A';
    prefs.end();
  }
  uart_config_t cfg = {};
  cfg.baud_rate = 31250;
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_DISABLE;
  cfg.stop_bits = UART_STOP_BITS_1;
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  cfg.source_clk = UART_SCLK_DEFAULT;
  if (uart_driver_install(PORT, RX_BUFFER, 0, 16, &g_events, 0) != ESP_OK
      || uart_param_config(PORT, &cfg) != ESP_OK) {
    Serial.println("[midi-trs] UART impossible : pas de MIDI TRS");
    return;
  }
  routeOutput(g_type);
  uint8_t* store = (uint8_t*)heap_caps_malloc(TX_QUEUE * sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (store) g_tx = xQueueCreateStatic(TX_QUEUE, sizeof(uint32_t), store, &g_txStruct);
  if (!g_tx || !startTask(txTask, "midi-trs-out", &g_txTcb) || !startTask(rxTask, "midi-trs-in", &g_rxTcb)) {
    Serial.println("[midi-trs] memoire insuffisante : pas de MIDI TRS");
    return;
  }
  g_present = true;
  Serial.printf("[midi-trs] entree GPIO %d, sortie type %c (GPIO %d)\n", Board::MIDI_IN, g_type, outPin(g_type));
}

bool present() { return g_present; }

void send(uint8_t status, uint8_t d1, uint8_t d2) {
  if (!g_present) return;
  const uint8_t n = status >= 0xF8 ? 1 : (status >= 0xF0 ? 0 : (uint8_t)(1 + dataLength(status)));
  if (!n) return;
  const uint32_t m = (uint32_t)status | ((uint32_t)d1 << 8) | ((uint32_t)d2 << 16) | ((uint32_t)n << 24);
  if (xQueueSend(g_tx, &m, pdMS_TO_TICKS(20)) != pdTRUE) g_txLost++;
}

char type() { return g_type; }

bool setType(char t) {
  if (t != 'A' && t != 'B') return false;
  if (g_present && t != g_type) routeOutput(t);
  g_type = t;
  Differe::nvsOctet(NVS_SPACE, NVS_KEY, (uint8_t)t);   // at the silence (§157)
  return true;
}

String json() {
  String j = "{\"present\":";
  j += g_present ? "true" : "false";
  j += ",\"type\":\""; j += g_type; j += "\"";
  j += ",\"in_gpio\":" + String(Board::MIDI_IN) + ",\"out_gpio\":" + String(outPin(g_type));
  j += ",\"rx\":" + String(g_rxMessages.load()) + ",\"tx\":" + String(g_txMessages.load());
  j += ",\"tx_lost\":" + String(g_txLost.load()) + ",\"rx_errors\":" + String(g_rxErrors.load());
  j += ",\"rx_waits\":" + String(g_rxWaits.load());
  j += ",\"tx_waiting\":" + String(g_tx ? (unsigned)uxQueueMessagesWaiting(g_tx) : 0u) + "}";
  return j;
}

#else   // not the AMYboard: no TRS

void begin() {}
bool present() { return false; }
void send(uint8_t, uint8_t, uint8_t) {}
char type() { return 'A'; }
bool setType(char) { return false; }
String json() { return "{\"present\":false}"; }

#endif

}  // namespace DinMidi
