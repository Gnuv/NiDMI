/*
 * I2sOut — the board's audio output, as the audio task sees it.
 *
 * The XIAO (default): the S3 as I2S master, 16-bit slots at 48 kHz.
 * The AMYboard (NIDMI_BOARD_AMYBOARD): the PCM9211 is set up over I2C, then the S3
 * opens its I2S as a SLAVE of the PCM9211's clocks (32-bit slots, BCK inverted) — the
 * shorepine/amy configuration (src/i2s.c). A slave whose master is silent never drains
 * its DMA: write() would block forever and the audio watch would reboot the board in a
 * loop. So begin() checks that the clocks arrive, measures their rate, and refuses
 * the audio when they do not — the rest of the board goes on.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <driver/i2s_std.h>

namespace I2sOut {

// Opens the output. false: no audio (said on the serial console).
bool begin();
// Writes FRAMES interleaved stereo frames; blocks until the DMA takes them.
void write(const int16_t* interleaved, size_t frames);
void end();
/* THE LATENCY (MESURES §526): how much sound waits in the DMA — 30 ms (the default), 20, 15 or 10, or 60 for a piece
 * nobody plays live. Longer, it
 * covers what holds the audio task up; shorter, a note is heard sooner. validLatency: the one a value means.
 * setLatency counts at the next begin() or reopen(); reopen() closes and opens the output again, clocks kept,
 * with nobody in write(). false: no output any more. */
uint32_t validLatency(uint32_t ms);
uint32_t latencyMs();
void setLatency(uint32_t ms);
bool reopen();
// The TX channel (for the DMA probes), nullptr when closed.
i2s_chan_handle_t txChan();
// The rate the output really runs at (the master's on the XIAO, measured on the AMYboard).
uint32_t sampleRate();
// The AMYboard: the PCM9211 answered on the I2C bus at the last begin() (the inventory says it).
bool codecPresent();

}  // namespace I2sOut
