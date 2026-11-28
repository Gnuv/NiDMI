/*
 * CvIo.h — the AMYboard's CV jacks: two inputs, two outputs, in VOLTS (MESURES §348).
 *
 * IN: an ADS1015 (I2C 0x48), single-shot conversions at 3 300 SPS, one channel every 5 ms: each
 * input read at 100 Hz (two I2C transactions a wake, ~5 % of core 0 — CvIo.cpp says why).
 * The board's input stage maps the jack to the ADC: shorepine's calibration (amyboard_support.c,
 * cv_read_task) — raw 10 064 = -5 V, 30 096 = +5 V; the jack takes -10..+10 V, the ADC resolves
 * -10..+6,3 V (above reads +6,3). Read by its own task (core 0, beside the sensors): it starts a
 * conversion and reads it at its next wake, sleeping in between.
 *
 * OUT: a GP8413 15-bit DAC (I2C 0x58), -10..+10 V at the jack: shorepine's cv_out() —
 * code = (V + 10) / 20 × 0x8000, little end first, register 0x02 (out 1) or 0x04 (out 2). Its
 * output range is set at EVERY start (register 0x01 = 0x11): the v1.5 boards' batch powers up at
 * half scale (-10..0 V). Both outputs start at 0 V.
 *
 * THE SCRIPTS: r("sys.cv1"), r("sys.cv2") read the inputs in volts — published by the loop when
 * they move by more than ~1,5 LSB (12 mV), so a script reads them at the pace it says:
 * « metro(5) : r("sys.cv1") : change() : … ». s("sys.cvout1", v), s("sys.cvout2", v) set an
 * output to v volts (NOT a gesture: every value counts, 0 V included); r("sys.cvout1") reads it
 * back. A pitch in 1 V/oct: « … : -(60) : /(12) : s("sys.cvout1") ».
 *
 * The task owns the bus while it writes and reads; the requests only POST a value and wake it.
 * Only on the AMYboard: elsewhere nothing is opened, present() is false.
 */
#pragma once
#include <Arduino.h>
#include <stdint.h>

namespace CvIo {

/** Once, at boot (after the PCM9211's setup has opened the I2C bus). */
void begin();
bool inputsPresent();
bool outputsPresent();

/** The latest reading of input `ch` (0, 1), in volts. */
float input(uint8_t ch);
/** For the loop's publication: true once when input `ch` moved since the last call. */
bool takeInput(uint8_t ch, float& volts);

/** Output `ch` (0, 1) to `volts` (clamped to -10..+10): posted, written by the task. Any task. */
void setOutput(uint8_t ch, float volts);
float output(uint8_t ch);
/** For the loop's publication of the outputs' read-back: true once after a change. */
bool takeOutput(uint8_t ch, float& volts);

/** {"inputs":…,"outputs":…,"in":[v,v],"raw":[r,r],"out":[v,v],"reads":…,"errors":…} */
String json();

}  // namespace CvIo
