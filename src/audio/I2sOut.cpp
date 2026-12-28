#include "I2sOut.h"
#include "../hardware/Board.h"

#include <Arduino.h>
#include <esp_timer.h>

#if NIDMI_BOARD_AMYBOARD
#include "AudioIn.h"
#include <Wire.h>
#else
#include <driver/gpio.h>
#include <esp32-hal-periman.h>
#endif

namespace I2sOut {

/* THE DEPTH OF THE DMA IS THE LATENCY (MESURES §526): a block just rendered goes behind all those that wait.
 * One descriptor per audio block (120 frames, AudioEngine's FRAMES): with 240, the task woke once for two
 * blocks and a note fell up to 5 ms late instead of 2.5. */
namespace {
constexpr uint32_t DMA_FRAMES = 120;
uint32_t descriptors = 12;                   // what is open, or what begin() will open
uint32_t descFor(uint32_t ms) { return ms <= 10 ? 4 : ms <= 15 ? 6 : ms <= 20 ? 8 : ms <= 30 ? 12 : 24; }
}
uint32_t validLatency(uint32_t ms) { return descFor(ms) * 5 / 2; }
uint32_t latencyMs() { return descriptors * 5 / 2; }
void setLatency(uint32_t ms) { descriptors = descFor(ms); }

#if !NIDMI_BOARD_AMYBOARD
// ── The XIAO: the S3 is the I2S master ──
namespace {
i2s_chan_handle_t tx = nullptr;
constexpr int PINS[] = {Board::I2S_BCLK, Board::I2S_LRCK, Board::I2S_DOUT};
}

/* What Arduino's I2SClass did, with a DMA of ours (its own is 6 × 240 frames, not adjustable). */
bool begin() {
  if (tx) return true;
  for (int pin : PINS) if (!perimanClearPinBus(pin)) return false;
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num  = descriptors;
  chan.dma_frame_num = DMA_FRAMES;
  chan.auto_clear    = true;                 // an underrun plays silence, never the last buffer
  if (i2s_new_channel(&chan, &tx, nullptr) != ESP_OK) { tx = nullptr; return false; }
  i2s_std_config_t std = {};
  std.clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(Board::SAMPLE_RATE);
  std.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  std.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  std.gpio_cfg.bclk = (gpio_num_t)Board::I2S_BCLK;
  std.gpio_cfg.ws   = (gpio_num_t)Board::I2S_LRCK;
  std.gpio_cfg.dout = (gpio_num_t)Board::I2S_DOUT;
  std.gpio_cfg.din  = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(tx, &std) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) {
    i2s_del_channel(tx);
    tx = nullptr;
    return false;
  }
  return true;
}

void write(const int16_t* interleaved, size_t frames) {
  if (!tx) return;
  const uint8_t* p = (const uint8_t*)interleaved;
  for (size_t left = frames * 2 * sizeof(int16_t); left;) {
    size_t written = 0;
    if (i2s_channel_write(tx, p, left, &written, portMAX_DELAY) != ESP_OK) return;
    p += written; left -= written;
  }
}
void end() {
  if (!tx) return;
  i2s_channel_disable(tx);
  i2s_del_channel(tx);
  tx = nullptr;
  for (int pin : PINS) gpio_reset_pin((gpio_num_t)pin);   // given back: nothing drives them any more
}
bool reopen() { end(); return begin(); }
i2s_chan_handle_t txChan() { return tx; }
uint32_t sampleRate() { return Board::SAMPLE_RATE; }
bool codecPresent() { return false; }

#else
// ── The AMYboard: the PCM9211 makes the clocks, the S3 follows ──
namespace {

i2s_chan_handle_t tx = nullptr;
bool codecAnswered = false;        // the PCM9211 took its registers (codecPresent())
i2s_chan_handle_t rx = nullptr;     // the audio input, when its option is on (AudioIn.h)
uint32_t rate = 0;

// The 16 → 32-bit conversion goes through a small buffer, in chunks (internal RAM is scarce).
constexpr size_t   CHUNK      = 32;
int32_t wide[CHUNK * 2];

/* The PCM9211 setup, register by register: shorepine/tulipcc, amyboard.py init_pcm9211()
 * (the same sequence in shorepine/amy i2s.c, AMYBOARD_ARDUINO). Main output from the ADC
 * (or the S/PDIF receiver when it locks), clocks at 512 fs from the oscillator, the S/PDIF
 * transmitter fed by AUXIN1. */
const uint8_t PCM9211_REGS[][2] = {
  {0x40, 0x33},   // power down ADC, DIR, DIT, OSC
  {0x40, 0xC0},   // normal operation for all
  {0x34, 0x00},   // DIR: both biphase amps on, input from RXIN0
  {0x26, 0x01},   // main out is DIR/ADC if no DIR sync
  {0x6B, 0x00},   // main output pins: DIR/ADC auto
  {0x30, 0x04},   // PLL sends 512 fs as SCK
  {0x31, 0x0A},   // XTI SCK as 512 fs too
  {0x60, 0x44},   // DIT sends S/PDIF from AUXIN1 through MPO0
  {0x61, 0x20},   // DIT SCK ratio = 512 fs
  {0x78, 0x3D},   // MPO0 = TXOUT, MPO1 = VOUT
  {0x6F, 0x40},   // MPIO_A = CLKST, MPIO_B = AUXIN2, MPIO_C = AUXIN1
};

/* Wire, the board's I2C master bus (17/18, also the front Grove port): the same TwoWire a
 * declared I2C component uses later, on the same pins — never a second controller there. */
bool setupPcm9211() {
  if (!Wire.begin(Board::CODEC_I2C_SDA, Board::CODEC_I2C_SCL, 400000)) {
    Serial.println("[audio] PCM9211 : le bus I2C (17/18) ne s'ouvre pas");
    return false;
  }
  uint8_t bad = 0;
  for (const auto& r : PCM9211_REGS) {
    Wire.beginTransmission(Board::PCM9211_ADDR);
    Wire.write(r[0]); Wire.write(r[1]);
    if (Wire.endTransmission() != 0) bad++;
  }
  codecAnswered = bad < sizeof(PCM9211_REGS) / sizeof(PCM9211_REGS[0]);
  if (!codecAnswered) {
    Serial.printf("[audio] PCM9211 : aucune reponse a l'adresse 0x%02x\n", Board::PCM9211_ADDR);
    return false;
  }
  if (bad) Serial.printf("[audio] PCM9211 : %u registres sur %u refuses\n", bad,
                         (unsigned)(sizeof(PCM9211_REGS) / sizeof(PCM9211_REGS[0])));
  return true;
}

void close() {
  if (rx) {
    AudioIn::detach();
    i2s_channel_disable(rx);
    i2s_del_channel(rx);
    rx = nullptr;
  }
  if (!tx) return;
  i2s_channel_disable(tx);
  i2s_del_channel(tx);
  tx = nullptr;
}

/* Writes `frames` frames of silence, giving up after `timeoutMs`. Returns the frames the
 * DMA took. */
size_t writeSilence(size_t frames, uint32_t timeoutMs) {
  memset(wide, 0, sizeof(wide));
  size_t done = 0;
  const int64_t until = esp_timer_get_time() + (int64_t)timeoutMs * 1000;
  while (done < frames) {
    const int64_t left = until - esp_timer_get_time();
    if (left <= 0) break;
    const size_t k = frames - done < CHUNK ? frames - done : CHUNK;
    size_t written = 0;
    i2s_channel_write(tx, wide, k * 2 * sizeof(int32_t), &written, pdMS_TO_TICKS(left / 1000 + 1));
    done += written / (2 * sizeof(int32_t));
    if (written < k * 2 * sizeof(int32_t)) break;
  }
  return done;
}

// The channels, on the clocks the PCM9211 already gives: the opening's second half, and all of reopen().
bool openChannels() {
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_SLAVE);
  chan.dma_desc_num  = descriptors;
  chan.dma_frame_num = DMA_FRAMES;
  chan.auto_clear    = true;                 // an underrun plays silence, never the last buffer
  /* THE AUDIO INPUT (AudioIn.h): the RX opened WITH the TX — full duplex, the same clocks. Its
   * DMA is the TX's size, in internal RAM: without it (refused), the output alone. */
  const bool duplex = AudioIn::wanted();
  if (duplex && i2s_new_channel(&chan, &tx, &rx) != ESP_OK) {
    tx = rx = nullptr;
    Serial.println("[audio] entree audio : canal refuse (memoire interne ?) — la sortie seule");
  }
  if (!tx && i2s_new_channel(&chan, &tx, nullptr) != ESP_OK) { tx = nullptr; return false; }

  i2s_std_config_t std = {};
  std.clk_cfg.sample_rate_hz  = Board::SAMPLE_RATE;
  std.clk_cfg.clk_src         = I2S_CLK_SRC_EXTERNAL;
  std.clk_cfg.ext_clk_freq_hz = Board::SAMPLE_RATE * 512;
  std.clk_cfg.mclk_multiple   = I2S_MCLK_MULTIPLE_512;
  /* 32-bit DATA, not 16 in 32-bit slots (MESURES §348): that halved the DMA buffers, the
   * engine's peaks were right, and nothing came out of the jack. Listen before trying again. */
  std.slot_cfg.data_bit_width = I2S_DATA_BIT_WIDTH_32BIT;
  std.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
  std.slot_cfg.slot_mode      = I2S_SLOT_MODE_STEREO;
  std.slot_cfg.slot_mask      = I2S_STD_SLOT_BOTH;
  std.slot_cfg.ws_width       = 32;
  std.slot_cfg.ws_pol         = false;
  std.slot_cfg.bit_shift      = false;       // shorepine: true gives TWO bits of delay as a slave
  std.slot_cfg.left_align     = false;
  std.slot_cfg.big_endian     = false;
  std.slot_cfg.bit_order_lsb  = false;
  std.gpio_cfg.mclk = (gpio_num_t)Board::I2S_MCLK;
  std.gpio_cfg.bclk = (gpio_num_t)Board::I2S_BCLK;
  std.gpio_cfg.ws   = (gpio_num_t)Board::I2S_LRCK;
  std.gpio_cfg.dout = (gpio_num_t)Board::I2S_DOUT;
  std.gpio_cfg.din  = rx ? (gpio_num_t)Board::I2S_DIN : I2S_GPIO_UNUSED;   // the PCM9211's ADC
  std.gpio_cfg.invert_flags.mclk_inv = false;
  std.gpio_cfg.invert_flags.bclk_inv = true; // the PCM9211's BCK
  std.gpio_cfg.invert_flags.ws_inv   = false;
  /* shorepine's order: both configured, then both enabled — the duplex pair shares its clock. */
  if (i2s_channel_init_std_mode(tx, &std) != ESP_OK) {
    Serial.println("[audio] I2S esclave : configuration refusee");
    close();
    return false;
  }
  if (rx && i2s_channel_init_std_mode(rx, &std) != ESP_OK) {
    Serial.println("[audio] entree audio : configuration refusee — la sortie seule");
    i2s_del_channel(rx);
    rx = nullptr;
  }
  if (i2s_channel_enable(tx) != ESP_OK) {
    Serial.println("[audio] I2S esclave : configuration refusee");
    close();
    return false;
  }
  if (rx && i2s_channel_enable(rx) != ESP_OK) {
    Serial.println("[audio] entree audio : canal refuse — la sortie seule");
    i2s_del_channel(rx);
    rx = nullptr;
  }
  return true;
}

}  // namespace

bool begin() {
  if (tx) return true;
  if (!setupPcm9211()) return false;
  delay(20);                                 // the PCM9211's PLL settles
  if (!openChannels()) return false;

  /* DO THE CLOCKS ARRIVE? The DMA takes its whole depth without a clock; past that, only a
   * running BCK drains it. Then the rate, measured over ~0.1 s of silence. */
  const size_t fill = (descriptors + 2) * DMA_FRAMES;
  if (writeSilence(fill, 300) < fill) {
    Serial.println("[audio] I2S esclave : aucune horloge de la PCM9211 (BCK/LRCK) — pas de son");
    close();
    return false;
  }
  const size_t probe = 40 * DMA_FRAMES;
  const int64_t t0 = esp_timer_get_time();
  const size_t got = writeSilence(probe, 400);
  const int64_t us = esp_timer_get_time() - t0;
  uint32_t measured = (got == probe && us > 0) ? (uint32_t)((uint64_t)probe * 1000000ULL / (uint64_t)us) : 0;
  rate = Board::SAMPLE_RATE;
  if (!measured) {
    Serial.println("[audio] I2S esclave : l'horloge s'est arretee pendant la mesure — pas de son");
    close();
    return false;
  }
  // The DMA's slack makes the measure a few % off: the nominal rate when it is that close.
  const uint32_t nominal[] = {44100, 48000, 32000, 88200, 96000};
  uint32_t best = measured;
  for (uint32_t n : nominal)
    if ((measured > n ? measured - n : n - measured) * 100 < n * 3) { best = n; break; }
  rate = best;
  Serial.printf("[audio] I2S esclave de la PCM9211 : %lu Hz mesures, %lu Hz retenus%s\n",
                (unsigned long)measured, (unsigned long)rate,
                rate == Board::SAMPLE_RATE ? "" : " — ATTENTION : pas la frequence prevue");
  if (rx) {
    AudioIn::attach(rx);
    Serial.printf("[audio] entree audio ouverte (GPIO %d)\n", Board::I2S_DIN);
  }
  return true;
}

void write(const int16_t* interleaved, size_t frames) {
  if (!tx) return;
  size_t done = 0;
  while (done < frames) {
    const size_t k = frames - done < CHUNK ? frames - done : CHUNK;
    /* NEVER STRICTLY ZERO. The PCM510x mutes itself after 1 024 frames of zeros (its « zero data detect », on by default in
     * this wiring) and opens again at the first note. One step of 24 bits, -138 dB, keeps it open; it needs both channels
     * at zero. A precaution: no crack was heard from the card with it, none was measured without. */
    for (size_t i = 0; i < k * 2; i++) wide[i] = ((int32_t)interleaved[done * 2 + i] << 16) | (1 << 8);
    size_t written = 0;
    i2s_channel_write(tx, wide, k * 2 * sizeof(int32_t), &written, portMAX_DELAY);
    done += k;
  }
}

void end() { close(); rate = 0; }
bool reopen() {
  close();
  if (!openChannels()) return false;
  if (rx) AudioIn::attach(rx);
  return true;
}
i2s_chan_handle_t txChan() { return tx; }
uint32_t sampleRate() { return rate ? rate : Board::SAMPLE_RATE; }
bool codecPresent() { return codecAnswered; }
#endif

}  // namespace I2sOut
