#include "CardText.h"
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include "modules/Module.h"
#include "../network/UsbNetBootstrap.h"
#include "../mapping/Repertoire.h"

namespace CardText {
namespace {
constexpr int N = 5, LEN = 40;
char texts[2][N][LEN];
std::atomic<uint8_t> current{0};
uint32_t last = 0;
}

const char* text(int what) {
  if (what < 1 || what >= N) return nullptr;
  return texts[current.load(std::memory_order_acquire)][what];
}

static void compose(char (*t)[LEN]) {
  /* The address one reaches the card at: the cable's when it lives, else the box's, else its own access point. */
  String ip = nidmi_usbnet::enabled() ? nidmi_usbnet::ip() : String("0.0.0.0");
  if (ip == "0.0.0.0" || ip.length() == 0) {
    const wifi_mode_t m = WiFi.getMode();   // the loop: the radio's transitions happen here (ServerCore)
    if ((m & WIFI_MODE_STA) && WiFi.status() == WL_CONNECTED) ip = WiFi.localIP().toString();
    else if (m & WIFI_MODE_AP) ip = WiFi.softAPIP().toString();
    else ip = "";
  }
  snprintf(t[Modules::CARD_IP], LEN, "%s", ip.c_str());
  const uint64_t mac = ESP.getEfuseMac();
  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = (uint8_t)((mac >> (8 * i)) & 0xff);
  snprintf(t[Modules::CARD_MAC], LEN, "%02x:%02x:%02x:%02x:%02x:%02x", b[0], b[1], b[2], b[3], b[4], b[5]);
  snprintf(t[Modules::CARD_CHIP], LEN, "%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3], b[4], b[5]);
  snprintf(t[Modules::CARD_COMPOSITION], LEN, "%u", (unsigned)Repertoire::numeroOuvert());
}

void begin() {
  compose(texts[0]);
  compose(texts[1]);
  Modules::cardText = text;
}

void refresh() {
  const uint32_t now = millis();
  if (now - last < 2000) return;
  last = now;
  const uint8_t spare = current.load(std::memory_order_relaxed) ^ 1;
  compose(texts[spare]);
  current.store(spare, std::memory_order_release);
}
}  // namespace CardText

/* The same, for an external (Imports.cpp): Talk (MESURES §515). */
extern "C" const char* nidmi_card_text(int what) { return CardText::text(what); }
