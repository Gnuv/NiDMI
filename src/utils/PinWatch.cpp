#include "PinWatch.h"
#include "PinMapper.h"
#include <driver/gpio.h>

namespace PinWatch {
namespace {
constexpr uint16_t AT_TOP = 3700, AT_BOTTOM = 400;   // of 4095: a pin that follows a pull goes beyond
constexpr uint32_t SETTLE_US = 100;                  // a long loose wire (1 nF) charged through 45 kohm
constexpr uint8_t  VOTES_OUT = 3, VOTES_IN = 2;      // agreeing readings: to call it unplugged, to call it back
constexpr uint16_t CALM_MS = 1000, DOUBT_MS = 100, UNPLUGGED_MS = 200;

/* True when the pin follows both pulls: nothing holds it. */
bool follows(ComponentConfig& c) {
  const gpio_num_t pin = (gpio_num_t)c.gpio;
  analogRead(c.gpio);                                // the ADC attached first: attaching removes the pulls
  gpio_pullup_en(pin);
  delayMicroseconds(SETTLE_US);
  c.pulledUp = analogRead(c.gpio);
  gpio_pullup_dis(pin);
  gpio_pulldown_en(pin);
  delayMicroseconds(SETTLE_US);
  c.pulledDown = analogRead(c.gpio);
  gpio_pulldown_dis(pin);
  return c.pulledUp >= AT_TOP && c.pulledDown <= AT_BOTTOM;
}
}  // namespace

bool watched(ComponentType type, uint8_t gpio) {
  return (type == ComponentType::POTENTIOMETER || type == ComponentType::VELOSTAT)
      && gpio <= 48 && PinMapper::hasAdc(gpio);      // a multiplexer's inputs cannot be asked
}

void begin(ComponentConfig& c) {
  c.unplugged = watched(c.type, c.gpio) && follows(c);
  c.pinVotes = 0;
  c.pinAskedAt = (uint16_t)millis();
}

bool service(ComponentConfig& c, ComponentState& s, MidiSender* midi) {
  if (!watched(c.type, c.gpio)) return false;
  const uint16_t period = c.pinVotes ? DOUBT_MS : c.unplugged ? UNPLUGGED_MS : CALM_MS;
  if ((uint16_t)((uint16_t)millis() - c.pinAskedAt) < period) return false;
  // A pad being struck is wired: its reading is not disturbed.
  if (c.type == ComponentType::VELOSTAT && !c.unplugged && s.last_note != 255) return false;
  c.pinAskedAt = (uint16_t)millis();
  if (follows(c) == c.unplugged) { c.pinVotes = 0; return false; }
  if (++c.pinVotes < (c.unplugged ? VOTES_IN : VOTES_OUT)) return false;
  c.pinVotes = 0;
  c.unplugged = !c.unplugged;
  if (c.unplugged && midi && s.last_note != 255) {   // a note it held is not left on
    if (c.type == ComponentType::VELOSTAT || s.note_on_time) midi->sendNoteOff(c.midi_channel, s.last_note, 0);
    s.last_note = 255;
    s.note_on_time = 0;
  }
  return true;
}
}  // namespace PinWatch
