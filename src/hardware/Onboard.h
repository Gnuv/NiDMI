/*
 * Onboard.h — what the BOARD itself carries, beside the GPIOs: its chips and its jacks.
 *
 * The I/O inventory showed a bare MCU: on the AMYboard, an ESP32-S3 with ten pins, the
 * I2C bus that the board always holds (the PCM9211, the CV converters, the Grove port)
 * seemingly free, and nothing of its TRS MIDI or its CV. The card says it, once, in
 * /api/pins/caps → "onboard": one entry per piece of the board, with its bus, its pins,
 * its I2C address and whether it answered at boot. The XIAO carries nothing: [].
 *
 *   {"id":"i2c","bus":"i2c","pins":{"sda":17,"scl":18},"hz":400000,"grove":true}
 *   {"id":"codec","chip":"PCM9211","bus":"i2c","addr":64,"present":true,"pins":{…}}
 *   {"id":"cv_in","chip":"ADS1015","bus":"i2c","addr":72,"present":true,"names":["sys.cv1","sys.cv2"]}
 *
 * Nothing here talks to a chip: it reads what the drivers found when they started
 * (I2sOut, CvIo, DinMidi, AudioIn). Never a scan from a request — the I2C bus is the
 * CV task's, at the sensors' priority.
 */
#pragma once
#include <Arduino.h>

namespace Onboard {

/** The JSON array of /api/pins/caps → "onboard". */
String json();

}  // namespace Onboard
