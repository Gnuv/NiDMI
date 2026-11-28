/*
 * Board.h — what differs from one board to the next, said ONCE.
 *
 * Two boards today:
 *  - the XIAO ESP32-S3 on its breadboard (default): an I2S DAC wired on D0/D1/D2,
 *    the S3 is the I2S MASTER, 48 kHz, 16-bit slots;
 *  - the AMYboard (shorepine, -DNIDMI_BOARD_AMYBOARD=1): an ESP32-S3 module with a
 *    PCM9211 (S/PDIF transceiver + ADC) and a PCM5101 DAC on the board. The PCM9211
 *    makes the clocks (MCLK = 512 fs, BCK, LRCK) and the S3 FOLLOWS them as an I2S
 *    SLAVE, 32-bit slots, BCK inverted. Its rate is the PCM9211's: 44.1 kHz with the
 *    board's oscillator (shorepine/amy, i2s.c). The PCM9211 is set up over I2C before
 *    the I2S opens (Pcm9211.cpp). The microSD slot is on the board's own SPI bus
 *    (10 CS, 11 MOSI, 12 SCK, 13 MISO: the generic esp32s3 variant's SPI pins), powered
 *    by the board's regulator — not by a breadboard.
 *
 * Pin numbers: shorepine/tulipcc, tulip/amyboard/pins.h (AMYboard v1.4-1.5).
 */
#pragma once
#include <stdint.h>

namespace Board {

#if NIDMI_BOARD_AMYBOARD
constexpr const char* NAME   = "amyboard";
constexpr bool IS_AMYBOARD = true;
constexpr int  I2S_BCLK      = 8;    // from the PCM9211
constexpr int  I2S_LRCK      = 2;    // from the PCM9211
constexpr int  I2S_DOUT      = 6;    // to the DAC (AMY calls it AMYOUT)
constexpr int  I2S_DIN       = 9;    // from the PCM9211's ADC: the audio input (AudioIn.h)
constexpr int  I2S_MCLK      = 3;    // from the PCM9211: 512 fs, the S3's I2S clock source
constexpr bool I2S_SLAVE     = true;
constexpr uint32_t SAMPLE_RATE = 44100;
constexpr int  CODEC_I2C_SDA = 17;   // the board's I2C master bus (also the front Grove port)
constexpr int  CODEC_I2C_SCL = 18;
constexpr uint8_t PCM9211_ADDR = 0x40;
constexpr int  MIDI_IN       = 21;   // TRS MIDI (DinMidi.h)
constexpr int  MIDI_OUT_A    = 14;
constexpr int  MIDI_OUT_B    = 15;
constexpr bool HAS_AUDIO_IN  = true;
/* The CV jacks (CvIo.h), on the same I2C bus: two inputs (ADS1015), two outputs (GP8413). */
constexpr bool HAS_CV        = true;
constexpr uint8_t ADS1015_ADDR = 0x48;
constexpr uint8_t GP8413_ADDR  = 0x58;
#else
constexpr const char* NAME   = "xiao-s3";
constexpr bool IS_AMYBOARD = false;
constexpr int  I2S_BCLK      = 1;    // D0 — MAQUETTE_V1.md §2.0 (the DAC)
constexpr int  I2S_LRCK      = 2;    // D1
constexpr int  I2S_DOUT      = 3;    // D2 (the DAC's DIN)
constexpr int  I2S_DIN       = -1;
constexpr int  I2S_MCLK      = -1;
constexpr bool I2S_SLAVE     = false;
constexpr uint32_t SAMPLE_RATE = 48000;
constexpr bool HAS_AUDIO_IN  = false;
constexpr bool HAS_CV        = false;
#endif

}  // namespace Board
