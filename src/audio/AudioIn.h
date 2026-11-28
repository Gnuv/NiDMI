/*
 * AudioIn.h — the AMYboard's audio input: the PCM9211's ADC, read by the S3's I2S RX (MESURES §348).
 *
 * The PCM9211 already sends its ADC on its main output (registers 0x26 / 0x6B, I2sOut.cpp) to
 * the S3's DIN (GPIO 9). The RX channel is opened with the TX, in FULL DUPLEX on the same
 * controller and the same clocks (shorepine/amy i2s.c) — a channel opened later on the same port
 * would not share BCK/LRCK. It costs internal RAM: its DMA is the TX's, 6 × 240 frames of 8
 * bytes = 11,5 Ko. So it is an OPTION of the interface, off by default (NVS `nidmi` / `audio_in`),
 * which takes effect at the next start: a board that never takes a sound in pays nothing.
 *
 * The audio task pulls one block of the input at the start of each of its blocks, always (the
 * DMA drains, the latency stays bounded): a ring in PSRAM between the DMA's 240-frame descriptors
 * and the engine's 120-frame blocks, kept between one descriptor and three — ~8 ms of input
 * latency on top of the output's. Too little in the ring: silence for what is missing, counted
 * (`underruns`); too much (an audio task held up, a flash write): the oldest dropped, counted
 * (`dropped`). Never a wait: the audio never waits for its input.
 *
 * Played by a cue through an `audio-in` block (cue keys `ain=<block>;aingain=<g>;ainsrc=<0..3>`,
 * AudioEngine.h), into its group's sum like any instrument — its FX, its envelope, its fader.
 * And heard without a cue, to test the jack: `POST /api/audio/input monitor=1` (until 0 or the
 * next start).
 *
 * Only on the AMYboard; elsewhere present() is false and nothing is opened.
 */
#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <driver/i2s_std.h>

namespace AudioIn {

/** The option, read once from the NVS (I2sOut::begin asks it before opening the channels). */
bool wanted();
/** Kept at the silence; true when it changed. Takes effect at the next start. */
bool setWanted(bool on);

/** I2sOut::begin, once the RX channel is enabled. */
void attach(i2s_chan_handle_t rx);
/** I2sOut's close: the channel is gone. */
void detach();
bool present();

/** The audio task, once per block: `frames` frames of the input into `l`/`r` (full scale 1.0).
 * false: nothing came (silence written). */
bool pull(float* l, float* r, size_t frames);

/** The test listening (no cue): the input straight to the output, after the gate. */
void setMonitor(bool on);
bool monitor();

/** {"present":…,"wanted":…,"monitor":…,"peak_l":…,"peak_r":…,"underruns":…,"dropped":…,…}
 * The peaks are since the last call (0..1). */
String json();

}  // namespace AudioIn
