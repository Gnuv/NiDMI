#pragma once
/* IS ANYTHING WIRED TO THIS PIN? (MESURES §512) An analog sensor declared on a pin where nothing is plugged reads
 * noise, and plays it: a forgotten potentiometer sent CC 7 without pause, took a sixth of core 0, kept the card from
 * ever being silent (no write to the flash, no update) and made the web server three times slower under load.
 *
 * The question is asked to the pin, not to its values: the chip's own pull-up then pull-down (~45 kohm) are put on
 * it and the ADC reads each. A pin in the air follows both to the rails; a wired potentiometer holds its place (up
 * to several hundred kohm), whatever it is doing. Judging by digital levels, once, at the setup, had silenced wired
 * sensors (MESURES §72): here the verdict takes several agreeing readings, is asked again for as long as the
 * component lives, and falls by itself when the sensor is plugged back.
 *
 * Unplugged, a component sends nothing, and it is SAID: the console, the health light, the pin in the app.
 * Only the single-pin analog sensors, whose wiring always holds the pin: potentiometer, velostat (10 kohm to
 * ground). Not the joysticks (one axis of several), nor the noise sampler, which may read the air on purpose. */
#include <Arduino.h>
#include "../components/ComponentTypes.h"
#include "../midi/MidiSender.h"

namespace PinWatch {
bool watched(ComponentType type, uint8_t gpio);
/* The setup: a first verdict, so that a pin in the air is never heard, not even once. */
void begin(ComponentConfig& config);
/* The sensors' task, after the component's turn (its next reading comes 10 ms later: the pin has settled).
 * True when the verdict has just changed. ~0.3 ms, once a second; more often while in doubt or unplugged. */
bool service(ComponentConfig& config, ComponentState& state, MidiSender* midi);
}  // namespace PinWatch
