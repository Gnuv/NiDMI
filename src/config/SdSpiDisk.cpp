#include "SdSpiDisk.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <vfs_api.h>
#include <soc/spi_struct.h>

extern "C" {
#include "ff.h"
#include "diskio.h"
#include "diskio_impl.h"
#include "esp_vfs_fat.h"
}

#include "../server/WebDebugConsole.h"

namespace SdSpiDisk {
namespace {

SPIClass* _spi = nullptr;
uint8_t   _cs = 255;
uint32_t  _hz = 10000000;
bool      _hc = false;                 // block addressing (SDHC/SDXC); otherwise byte addressing
bool      _v2 = false;
bool      _ready = false;
uint32_t  _sectors = 0;
uint32_t  _cmd8Echo = 0;
uint8_t   _pdrv = 0xFF;
char      _mountPoint[16] = "";
FATFS*    _fatfs = nullptr;            // the volume FatFs mounted (geometry for the cluster maps)
volatile uint32_t _written = 0;        // files created, replaced or removed by us
volatile uint32_t _generation = 0;     // bumped at every successful mount: what was learnt about the previous one is stale
volatile uint32_t _blocksRead = 0, _crcErrors = 0, _retries = 0;
/* HEALTH. `_crcGood`: blocks whose CRC16 matched since the mount — once a card has proven
 * it sends valid CRCs (CRC_PROVEN blocks), a mismatch is a corrupted transfer and the
 * block is READ AGAIN instead of reaching the audio. A card that never sends a valid CRC
 * (some cheap ones do not compute it in SPI mode) is never rejected: counted only.
 * `_failStreak`: reads that failed after all their attempts, in a row — the signature of a
 * card that was pulled out or lost its contact (SdCard watches it). */
volatile uint32_t _blocksWritten = 0;
volatile uint32_t _lastBusyUs = 0;                       // the last written block's programming time
volatile uint32_t _lastSettleUs = 0;                     // until it answered CMD13 again
volatile int32_t _lastStatus = -1;
char _lastReinit[96] = "";                               // initialising it again after it went silent
volatile uint32_t _reinits = 0;
volatile bool _writeReset = false;                       // the card reset under a write: the next ones fail at once                       // CMD13 right after it: R1<<8 | R2, -1 = none
volatile uint32_t _crcGood = 0, _crcRejected = 0, _failStreak = 0, _failTotal = 0;
/* THE BUS SPEED FALLS BACK BY ITSELF: a flaky wire at 40 or 20 MHz shows as reads that must be done
 * again. TROUBLE_LIMIT of them within TROUBLE_WINDOW_MS and the clock is HALVED (down to
 * MIN_HZ) — slower, but the streams hold; a card that answers badly at 5 MHz is another
 * problem. It never climbs back by itself (a stable concert beats a fast one) — except that
 * SdCard gives a card that was LOST and comes back one new chance at the nominal clock (a power
 * transient resets the card, and the driver reads that as a burst of failed reads: §208). */
constexpr uint32_t TROUBLE_LIMIT = 3, TROUBLE_WINDOW_MS = 3000, MIN_HZ = 5000000;
uint32_t _troubleStartMs = 0, _troubleCount = 0;
volatile uint32_t _fallbacks = 0;
void _noteTrouble() {
  const uint32_t now = millis();
  if (!_troubleCount || now - _troubleStartMs > TROUBLE_WINDOW_MS) { _troubleStartMs = now; _troubleCount = 0; }
  if (++_troubleCount < TROUBLE_LIMIT || _hz / 2 < MIN_HZ) return;
  _troubleCount = 0;
  _hz = _hz / 2;
  _fallbacks = _fallbacks + 1;
  NIDMI_WEB_LOG("[SD] lectures a refaire en rafale : l'horloge du bus passe a %lu MHz", (unsigned long)(_hz / 1000000UL));
}
volatile uint32_t _forceBad = 0;        // BENCH: the next reads each have their FIRST block corrupted (a noisy bus: one retry each)
bool              _corruptNext = false;
volatile bool     _outage = false;      // the bench simulates a card pulled out: every read fails until...
volatile uint32_t _outageEndMs = 0;     // ... this time (a window, like a real outage: whoever reads, fails)
constexpr uint32_t CRC_PROVEN = 64;
/* DIAGNOSTIC: the last failed attempts of a read — which sector, which step, which task.
 * A failure is not always the wire: a sector the card refuses (beyond its end) fails the
 * same way, three times. */
struct FailedAttempt { uint32_t ms, sector, n, hz; uint8_t stage, value; char task[12]; };
constexpr int FAILED_RING = 12;
FailedAttempt _failed[FAILED_RING];
volatile uint32_t _failedCount = 0;
enum : uint8_t { STAGE_BUSY = 1, STAGE_CMD = 2, STAGE_TOKEN = 3, STAGE_CRC = 4, STAGE_MULTI = 5,
                 STAGE_WBUSY = 6, STAGE_WCMD = 7, STAGE_WRESP = 8, STAGE_WDONE = 9,
                 STAGE_WGONE = 10 };   // a write (§248)
uint8_t _lastToken = 0xFF;
void _noteFailed(uint32_t sector, uint32_t n, uint8_t stage, uint8_t value) {
  FailedAttempt& f = _failed[_failedCount % FAILED_RING];
  f.ms = millis(); f.sector = sector; f.n = n; f.hz = _hz; f.stage = stage; f.value = value;
  strlcpy(f.task, pcTaskGetName(nullptr), sizeof f.task);
  _failedCount = _failedCount + 1;
}
/* THE BUS, one transaction at a time: FatFs serialises its own reads, but `probe()` (the
 * supervisor) reads a sector behind its back. */
StaticSemaphore_t _busBuffer;
SemaphoreHandle_t _bus = xSemaphoreCreateMutexStatic(&_busBuffer);
struct BusLock {
  BusLock()  { if (_bus) xSemaphoreTake(_bus, portMAX_DELAY); }
  ~BusLock() { if (_bus) xSemaphoreGive(_bus); }
};

/* The file system as seen by Arduino's `File` API: a VFS implementation with its
 * mount point, like SDFS in the library. Created at mount time, not at static
 * initialisation. */
class Disk : public fs::FS {
public:
  Disk() : fs::FS(fs::FSImplPtr(new VFSImpl())) {}
  void mountPoint(const char* p) { _impl->mountpoint(p); }
};
Disk* _fs = nullptr;

constexpr uint8_t DATA_TOKEN = 0xFE;

inline void _select()   { digitalWrite(_cs, LOW); }
inline void _deselect() { digitalWrite(_cs, HIGH); _spi->transfer(0xFF); }   // the card releases MISO

/* THE DEADLINES ARE WALL TIME, THE CARD'S ANSWER IS NOT. A task above this one on its core (the
 * storage task's flash walk at boot, §242) can keep it off the processor past a deadline while
 * the card, not clocked, waits: the loop then gave up without having asked — a read abandoned
 * half-way, whose data block the next attempts read as their answers (the letters of a
 * directory), three failures, and the bus clock halved for the rest of the evening (§245). Past
 * a deadline, the card is asked GRACE_POLLS more times, without yielding, before concluding. */
constexpr int GRACE_POLLS = 256;

/* The card is ready when it returns 0xFF (it holds MISO at 0 while it is busy). */
bool _waitReady(uint32_t ms) {
  const uint32_t t0 = millis();
  uint8_t r;
  do {
    r = _spi->transfer(0xFF);
    if (r != 0xFF && millis() - t0 > 4) vTaskDelay(1);      // a busy or absent card: yield (core 0's IDLE task)
  } while (r != 0xFF && millis() - t0 < ms);
  for (int i = 0; i < GRACE_POLLS && r != 0xFF; i++) r = _spi->transfer(0xFF);   // see GRACE_POLLS
  return r == 0xFF;
}

/* A command: six bytes, then R1 (bit 7 drops, ten bytes at most) and, if `r32`,
 * the four bytes of an R3/R7. CRC: only CMD0 and CMD8 are checked. */
uint8_t _cmd(uint8_t cmd, uint32_t arg, uint8_t crc, uint32_t* r32 = nullptr) {
  uint8_t p[6] = { (uint8_t)(0x40 | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16),
                   (uint8_t)(arg >> 8), (uint8_t)arg, crc };
  _spi->writeBytes(p, 6);
  if (cmd == 12) _spi->transfer(0xFF);                   // STOP_TRANSMISSION: one stuff byte
  uint8_t r1 = 0xFF;
  for (int i = 0; i < 10; i++) { r1 = _spi->transfer(0xFF); if (!(r1 & 0x80)) break; }
  if (r32) {
    uint32_t v = 0;
    if (r1 != 0xFF) for (int i = 0; i < 4; i++) v = (v << 8) | _spi->transfer(0xFF);
    *r32 = v;
  }
  return r1;
}

/* CRC16-CCITT (poly 0x1021, init 0) of a block's data, by a table of 256 words in internal RAM. Bit by bit,
 * it took as long as the wire: 380 us per 512-byte block, a third of the reading time (measured). */
DRAM_ATTR uint16_t _crcTable[256];
void _buildCrcTable() {
  for (int i = 0; i < 256; i++) {
    uint16_t c = (uint16_t)(i << 8);
    for (int k = 0; k < 8; k++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
    _crcTable[i] = c;
  }
}
__attribute__((optimize("O3"))) inline uint16_t _crc16(const uint8_t* d, size_t n, uint16_t c = 0) {
  while (n--) c = (uint16_t)((c << 8) ^ _crcTable[(uint8_t)((c >> 8) ^ *d++)]);
  return c;
}

/* 512 BYTES, READ WHILE THE LAST ONES ARE COPIED. The SPI takes 64 bytes at a time in its registers: the
 * processor copies and checks one load WHILE the next one is on the wire, where transferBytes() sends,
 * waits, copies, then sends again. Returns the CRC of what was read. Between beginTransaction and
 * endTransaction only: the bus is ours, its clock and mode are set. Measured on the AMYboard, scattered
 * reads of 16 KB, with the table: 920 KB/s -> 1 574 at 20 MHz, 2 602 at 40 (PROPOSITION_GROS_KITS §3). */
constexpr int SPI_LOAD = 64, SPI_WORDS = SPI_LOAD / 4;
__attribute__((optimize("O3"))) uint16_t _readBlock512(uint8_t* out) {
  spi_dev_t* const spi = &GPSPI2;                         // Arduino's SPI on the S3 (FSPI)
  uint32_t load[SPI_WORDS];
  uint16_t crc = 0;
  spi->ms_dlen.ms_data_bitlen = SPI_LOAD * 8 - 1;
  for (int i = 0; i < SPI_WORDS; i++) spi->data_buf[i] = 0xFFFFFFFFu;   // what MOSI sends meanwhile
  for (int k = 0; k <= 512 / SPI_LOAD; k++) {
    const bool more = k < 512 / SPI_LOAD;
    if (more) { spi->cmd.update = 1; while (spi->cmd.update) {} spi->cmd.usr = 1; }
    if (k) { memcpy(out, load, SPI_LOAD); crc = _crc16((const uint8_t*)load, SPI_LOAD, crc); out += SPI_LOAD; }
    if (!more) break;
    while (spi->cmd.usr) {}
    for (int i = 0; i < SPI_WORDS; i++) { load[i] = spi->data_buf[i]; spi->data_buf[i] = 0xFFFFFFFFu; }
  }
  return crc;
}

/* A data block after a read command: the 0xFE token, `n` bytes, the CRC16.
 * A bad CRC is counted; it is REJECTED (false: the caller reads again) once the card has
 * proven that it sends valid ones (see `_crcGood`). */
bool _block(uint8_t* buf, size_t n) {
  const uint32_t t0 = millis();
  uint8_t tok;
  do {
    tok = _spi->transfer(0xFF);
    if (tok == 0xFF && millis() - t0 > 4) vTaskDelay(1);   // a slow card: yield
  } while (tok == 0xFF && millis() - t0 < 300);
  for (int i = 0; i < GRACE_POLLS && tok == 0xFF; i++) tok = _spi->transfer(0xFF);
  _lastToken = tok;
  if (tok != DATA_TOKEN) return false;
  uint16_t computed;
  if (n == 512 && _spi == &SPI) computed = _readBlock512(buf);
  else { _spi->transferBytes(nullptr, buf, n); computed = _crc16(buf, n); }
  const uint16_t received = _spi->transfer16(0xFFFF);
  if (_corruptNext && n == 512) { _corruptNext = false; }                        // simulated corruption: falls through
  else if (received == computed) { _crcGood = _crcGood + 1; return true; }
  _crcErrors = _crcErrors + 1;
  if (_crcGood >= CRC_PROVEN) { _crcRejected = _crcRejected + 1; return false; }
  return true;
}

/* INITIALISATION, at 400 kHz. Every failure names its step. */
bool _initialise(String& reason) {
  pinMode(_cs, OUTPUT);
  digitalWrite(_cs, HIGH);
  _spi->beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  bool ok = false;
  auto finish = [&]() { _deselect(); _spi->endTransaction(); return ok; };

  for (int i = 0; i < 20; i++) _spi->transfer(0xFF);      // 160 pulses, CS high
  uint8_t r = 0xFF;
  for (int attempt = 0; attempt < 5 && r != 0x01; attempt++) {
    _select();
    _waitReady(50);                                       // a busy card: the wait is ignored
    r = _cmd(0, 0, 0x95);
    _deselect();
    if (r != 0x01) for (int i = 0; i < 10; i++) _spi->transfer(0xFF);
  }
  if (r != 0x01) {
    reason = r == 0xFF ? "CMD0 : aucune reponse (carte absente, fils, alimentation)"
                       : "CMD0 : reponse inattendue 0x" + String(r, HEX);
    return finish();
  }

  /* CMD8: a piece of INFORMATION. R1 = 0x01: a v2 card; 0x05: "illegal command",
   * a v1 card. The echo (0x1AA) is noted, never demanded. */
  _select();
  uint32_t r7 = 0;
  const uint8_t r8 = _cmd(8, 0x1AA, 0x87, &r7);
  _deselect();
  _v2 = (r8 == 0x01);
  _cmd8Echo = _v2 ? r7 : 0;
  if (_v2 && (r7 & 0xFFF) != 0x1AA)
    NIDMI_WEB_LOG("[SD] CMD8 : echo 0x%08lX au lieu de 0x1AA — carte non conforme, on continue", (unsigned long)r7);

  /* ACMD41: leave idle. HCS (bit 30) if v2. Up to 1.5 s. */
  uint32_t t0 = millis();
  do {
    _select(); _cmd(55, 0, 0x01); _deselect();
    _select(); r = _cmd(41, _v2 ? 0x40000000UL : 0, 0x01); _deselect();
    if (r == 0x01) vTaskDelay(pdMS_TO_TICKS(10));
  } while (r == 0x01 && millis() - t0 < 1500);
  if (r != 0x00) {
    reason = r == 0x01 ? "ACMD41 : la carte reste au repos apres 1,5 s (alimentation trop faible ?)"
                       : "ACMD41 : reponse 0x" + String(r, HEX) + " (carte MMC ou non supportee)";
    return finish();
  }

  /* Addressing: CCS (OCR bit 30). Otherwise by bytes, 512-byte blocks. */
  uint32_t ocr = 0;
  _select(); r = _cmd(58, 0, 0x01, &ocr); _deselect();
  _hc = (r == 0x00) && (ocr & (1UL << 30));
  if (!_hc) {
    _select(); r = _cmd(16, 512, 0x01); _deselect();
    if (r != 0x00) { reason = "CMD16 : longueur de bloc refusee (0x" + String(r, HEX) + ")"; return finish(); }
  }

  /* The capacity: the CSD (CMD9), a 16-byte block. */
  uint8_t csd[16];
  _select();
  r = _cmd(9, 0, 0x01);
  const bool readOk = (r == 0x00) && _block(csd, 16);
  _deselect();
  if (!readOk) { reason = "CMD9 : CSD illisible"; return finish(); }
  if ((csd[0] >> 6) == 1) {                               // CSD v2 (SDHC/SDXC)
    const uint32_t c = ((uint32_t)(csd[7] & 0x3F) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
    _sectors = (c + 1) * 1024;
  } else {                                                // CSD v1
    const uint32_t readBlLen = csd[5] & 0x0F;
    const uint32_t c = ((uint32_t)(csd[6] & 3) << 10) | ((uint32_t)csd[7] << 2) | (csd[8] >> 6);
    const uint32_t m = ((csd[9] & 3) << 1) | (csd[10] >> 7);
    _sectors = (uint32_t)(((uint64_t)(c + 1) << (m + 2) << readBlLen) >> 9);
  }
  ok = true;
  return finish();
}

/* Read `n` sectors: a single one (CMD17) or in one go (CMD18). Three attempts. */
bool _readSectors(uint8_t* buf, uint32_t sector, uint32_t n) {
  BusLock lock;
  if (_outage) {                                          // simulated loss: fails like a pulled card, at once
    if ((int32_t)(millis() - _outageEndMs) < 0) {
      _failStreak = _failStreak + 1; _failTotal = _failTotal + 1;
      return false;
    }
    _outage = false;                                      // the card is "back"
  }
  _spi->beginTransaction(SPISettings(_hz, MSBFIRST, SPI_MODE0));
  bool ok = false;
  for (int attempt = 0; attempt < 3 && !ok; attempt++) {
    if (attempt) { _retries = _retries + 1; _noteTrouble(); }
    else if (_forceBad) { _forceBad = _forceBad - 1; _corruptNext = true; }          // bench: this read's first block is corrupted
    _select();
    if (!_waitReady(300)) { _deselect(); _noteFailed(sector, n, STAGE_BUSY, 0); continue; }
    const uint32_t address = _hc ? sector : (sector << 9);
    const uint8_t r1 = _cmd(n == 1 ? 17 : 18, address, 0x01);
    if (r1 != 0x00) {
      _noteFailed(sector, n, STAGE_CMD, r1);
    } else if (n == 1) {
      _lastToken = 0xFF;
      ok = _block(buf, 512);
      if (!ok) _noteFailed(sector, n, _lastToken == DATA_TOKEN ? STAGE_CRC : STAGE_TOKEN, _lastToken);
    } else {
      uint32_t i = 0;
      for (; i < n; i++) if (!_block(buf + 512 * i, 512)) break;
      _cmd(12, 0, 0x01);
      _waitReady(300);
      ok = (i == n);
      if (!ok) _noteFailed(sector + i, n, STAGE_MULTI, _lastToken);
    }
    _deselect();
  }
  _spi->endTransaction();
  if (ok) { _blocksRead = _blocksRead + n; _failStreak = 0; }
  else    { _failStreak = _failStreak + 1; _failTotal = _failTotal + 1; }
  return ok;
}

/* Writing stays at 20 MHz: the CRC we send is a dummy, a bit lost on the wire would be written as it is. */
uint32_t _writeHz() { return _hz < 20000000u ? _hz : 20000000u; }

/* WRITE `n` sectors, one at a time (CMD24): the token, 512 bytes, a dummy CRC (SPI mode does not
 * check it), the card's data response (xxx0 0101: accepted), then its busy time — up to 250 ms by
 * the specification for an SDHC, more for a cheap one. Three attempts per sector. Only the sd-card
 * task writes (SdCard::requestWrite), and only under /sfz: the editor's kits (MESURES §248). */
bool _writeSectors(const uint8_t* buf, uint32_t sector, uint32_t n) {
  BusLock lock;
  if (_outage && (int32_t)(millis() - _outageEndMs) < 0) return false;   // simulated loss: writes fail too
  if (_writeReset) return false;                          // it reset under this file's write: it would again
  _spi->beginTransaction(SPISettings(_writeHz(), MSBFIRST, SPI_MODE0));
  bool ok = true;
  for (uint32_t i = 0; i < n && ok; i++) {
    ok = false;
    for (int attempt = 0; attempt < 3 && !ok; attempt++) {
      const uint32_t s = sector + i;
      _select();
      if (!_waitReady(500)) { _deselect(); _noteFailed(s, 1, STAGE_WBUSY, 0); continue; }
      const uint8_t r1 = _cmd(24, _hc ? s : (s << 9), 0x01);
      if (r1 != 0x00) { _deselect(); _noteFailed(s, 1, STAGE_WCMD, r1); continue; }
      _spi->transfer(0xFF);                              // one byte before the token
      _spi->transfer(DATA_TOKEN);
      _spi->writeBytes(buf + 512 * i, 512);
      _spi->transfer16(0xFFFF);                          // CRC, unchecked in SPI mode
      uint8_t resp = 0xFF;                               // the data response: within a few bytes
      for (int k = 0; k < 8 && resp == 0xFF; k++) resp = _spi->transfer(0xFF);
      if ((resp & 0x1F) != 0x05) { _waitReady(1000); _deselect(); _noteFailed(s, 1, STAGE_WRESP, resp); continue; }
      const uint32_t t0 = micros();
      ok = _waitReady(1000);                             // accepted, then programmed
      _lastBusyUs = micros() - t0;
      _deselect();
      if (!ok) { _noteFailed(s, 1, STAGE_WDONE, 0); continue; }
      /* The card must still answer once programmed: SEND_STATUS. A card that reset during its
       * busy time (its supply sagging under the programming current) releases MISO — the wait
       * above then ends early — and answers nothing any more until it is initialised again. */
      uint8_t sr1 = 0xFF, sr2 = 0xFF;
      const uint32_t t1 = micros();
      do {
        _select();
        sr1 = _cmd(13, 0, 0x01);
        sr2 = _spi->transfer(0xFF);
        _deselect();
        if (sr1 == 0xFF && micros() - t1 > 4000) vTaskDelay(1);
      } while (sr1 == 0xFF && micros() - t1 < 250000);
      _lastSettleUs = micros() - t1;
      _lastStatus = sr1 == 0xFF ? -2 : (int32_t)((sr1 << 8) | sr2);
      if (sr1 != 0x00 || sr2 != 0x00) {
        ok = false;
        _noteFailed(s, 1, STAGE_WGONE, (uint8_t)(_lastBusyUs > 25500 ? 255 : _lastBusyUs / 100));
        if (sr1 == 0xFF) {                               // gone: answers CMD0 again if it reset
          _spi->endTransaction();
          String why;
          const bool back = _initialise(why);
          strlcpy(_lastReinit, back ? "ok" : why.c_str(), sizeof _lastReinit);
          _reinits = _reinits + 1;
          _writeReset = true;
          _spi->beginTransaction(SPISettings(_writeHz(), MSBFIRST, SPI_MODE0));
          break;
        }
      }
    }
  }
  _spi->endTransaction();
  if (ok) _blocksWritten = _blocksWritten + n;
  return ok;
}

// ── FatFs: the drive (written under /sfz only: SdCard::requestWrite) ────────
DSTATUS _ffInit(BYTE)   { return _ready ? 0 : STA_NOINIT; }
DSTATUS _ffStatus(BYTE) { return _ready ? 0 : STA_NOINIT; }
DRESULT _ffRead(BYTE, BYTE* b, DWORD sec, UINT n) {
  if (!_ready) return RES_NOTRDY;
  return _readSectors(b, sec, n) ? RES_OK : RES_ERROR;
}
DRESULT _ffWrite(BYTE, const BYTE* b, DWORD sec, UINT n) {
  if (!_ready) return RES_NOTRDY;
  return _writeSectors(b, sec, n) ? RES_OK : RES_ERROR;
}
DRESULT _ffIoctl(BYTE, BYTE cmd, void* buff) {
  switch (cmd) {
    case CTRL_SYNC:        return RES_OK;
    case GET_SECTOR_COUNT: *((DWORD*)buff) = _sectors; return RES_OK;
    case GET_SECTOR_SIZE:  *((WORD*)buff) = 512; return RES_OK;
    case GET_BLOCK_SIZE:   *((DWORD*)buff) = 1; return RES_OK;
  }
  return RES_PARERR;
}

}  // namespace

bool mount(SPIClass& spi, uint8_t cs, uint32_t hz, const char* mountPoint, String& reason) {
  if (_ready) return true;
  if (!_crcTable[1]) _buildCrcTable();
  _spi = &spi; _cs = cs; _hz = hz;
  _blocksRead = _crcErrors = _retries = 0;
  _crcGood = _crcRejected = _failStreak = _failTotal = 0;
  _troubleCount = 0; _fallbacks = 0;
  if (!_initialise(reason)) return false;

  if (ff_diskio_get_drive(&_pdrv) != ESP_OK || _pdrv == 0xFF) {
    reason = "FatFs : plus de lecteur libre"; return false;
  }
  static ff_diskio_impl_t impl;
  impl.init = &_ffInit; impl.status = &_ffStatus; impl.read = &_ffRead;
  impl.write = &_ffWrite; impl.ioctl = &_ffIoctl;
  ff_diskio_register(_pdrv, &impl);
  _ready = true;
  strlcpy(_mountPoint, mountPoint, sizeof(_mountPoint));

  char drv[3] = { (char)('0' + _pdrv), ':', 0 };
  FATFS* fatfs = nullptr;
  if (esp_vfs_fat_register(mountPoint, drv, 5, &fatfs) != ESP_OK) {
    _ready = false; ff_diskio_register(_pdrv, nullptr); _pdrv = 0xFF;
    reason = "esp_vfs_fat_register a echoue (point de montage deja pris ?)";
    return false;
  }
  const FRESULT res = f_mount(fatfs, drv, 1);
  if (res != FR_OK) {
    esp_vfs_fat_unregister_path(mountPoint);
    _ready = false; ff_diskio_register(_pdrv, nullptr); _pdrv = 0xFF;
    reason = res == FR_NO_FILESYSTEM
        ? String("aucun systeme de fichiers FAT lisible : la carte est-elle formatee en FAT32 ?")
        : "FatFs : f_mount a echoue (code " + String((int)res) + ")";
    return false;
  }
  if (!_fs) _fs = new Disk();
  _fs->mountPoint(mountPoint);
  _fatfs = fatfs;
  _generation = _generation + 1;
  return true;
}

void unmount() {
  if (!_ready) return;
  char drv[3] = { (char)('0' + _pdrv), ':', 0 };
  f_mount(nullptr, drv, 0);
  esp_vfs_fat_unregister_path(_mountPoint);
  ff_diskio_register(_pdrv, nullptr);
  _ready = false;
  _pdrv = 0xFF;
  _sectors = 0;
}

bool        mounted()       { return _ready; }

/* THE DIRECT PATH (cluster maps, src/audio/SdClusters.h): whole sectors, straight from the bus,
 * without FatFs. One transaction, bus-locked, with the driver's retries and CRC checks. */
bool readSectors(uint8_t* buf, uint32_t sector, uint32_t count) {
  if (!_ready || !count) return false;
  return _readSectors(buf, sector, count);
}
uint32_t generation() { return _generation; }
uint32_t contentGeneration() { return (_generation << 16) + (_written & 0xFFFF); }
void bumpGeneration() { _generation = _generation + 1; }

/* The volume's geometry, as FatFs worked it out at the mount. Only what the cluster maps can serve:
 * FAT16 or FAT32 with 512-byte sectors (the SD card's). */
bool fsGeometry(FsGeometry& out) {
  if (!_ready || !_fatfs) return false;
  const FATFS* f = _fatfs;
#if FF_MAX_SS != FF_MIN_SS
  const uint32_t sectorSize = f->ssize;
#else
  const uint32_t sectorSize = FF_MIN_SS;
#endif
  if (sectorSize != 512) return false;
  if (f->fs_type != FS_FAT16 && f->fs_type != FS_FAT32) return false;
  out.fatBits = (f->fs_type == FS_FAT32) ? 32 : 16;
  out.fatBase = (uint32_t)f->fatbase;
  out.dataBase = (uint32_t)f->database;
  out.clusterSectors = f->csize;
  out.nEntries = (uint32_t)f->n_fatent;
  return out.clusterSectors != 0;
}

/* Where a file starts: its first cluster and its size, read from its directory entry by FatFs's own
 * f_open (a file object of ours: the Arduino `File` hides it). `path` is under the mount point:
 * "/samples/x.wav". */
bool fileStart(const char* path, uint32_t& startCluster, uint32_t& bytes) {
  if (!_ready || _pdrv == 0xFF || !path) return false;
  char full[320];                       // a kit's sample: its folder and its own path
  snprintf(full, sizeof full, "%c:%s", (char)('0' + _pdrv), path);
  FIL* fil = (FIL*)heap_caps_calloc(1, sizeof(FIL), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!fil) return false;
  bool ok = false;
  if (f_open(fil, full, FA_READ) == FR_OK) {
    startCluster = (uint32_t)fil->obj.sclust;
    bytes = (uint32_t)fil->obj.objsize;
    ok = startCluster >= 2;
    f_close(fil);
  }
  heap_caps_free(fil);
  return ok;
}
uint64_t    capacityBytes() { return (uint64_t)_sectors * 512ULL; }
const char* type()          { return _hc ? "SDHC/SDXC" : "SD"; }
uint32_t    cmd8Echo()      { return _cmd8Echo; }
uint32_t    blocksRead()    { return _blocksRead; }
uint32_t    crcErrors()     { return _crcErrors; }
uint32_t    retries()       { return _retries; }
uint32_t    frequency()     { return _hz; }
uint32_t    fallbacks()     { return _fallbacks; }
uint32_t    crcRejected()   { return _crcRejected; }
uint32_t    failStreak()    { return _failStreak; }
uint32_t    failTotal()     { return _failTotal; }
String failedAttemptsJson() {
  static const char* const names[] = { "", "busy", "cmd", "token", "crc", "multi", "wbusy", "wcmd", "wresp", "wdone", "wgone" };
  String j = "{\"count\":" + String((unsigned long)_failedCount) + ",\"sectors\":" + String((unsigned long)_sectors) + ",\"last\":[";
  const uint32_t total = _failedCount;
  const uint32_t first = total > FAILED_RING ? total - FAILED_RING : 0;
  for (uint32_t k = first; k < total; k++) {
    const FailedAttempt& f = _failed[k % FAILED_RING];
    if (k > first) j += ",";
    j += "{\"ms\":" + String((unsigned long)f.ms) + ",\"sector\":" + String((unsigned long)f.sector)
       + ",\"n\":" + String((unsigned long)f.n) + ",\"mhz\":" + String((unsigned long)(f.hz / 1000000UL))
       + ",\"stage\":\"" + names[f.stage < sizeof names / sizeof *names ? f.stage : 0] + "\",\"value\":" + String((unsigned)f.value)
       + ",\"task\":\"" + String(f.task) + "\"}";
  }
  return j + "]}";
}
void        simulateNoise(uint32_t blocks) { _forceBad = blocks; }
void        simulateOutage(uint32_t ms) { _outageEndMs = millis() + ms; _outage = true; _failStreak = _failStreak + 1; }   // the first failure is noticed now
bool        probe() {
  if (!_ready) return false;
  uint8_t sector[512];
  return _readSectors(sector, 0, 1);
}

File open(const char* path) {
  if (!_ready || !_fs) return File();
  return _fs->open(path, FILE_READ);
}

/* Creates the folders of `full` ("0:/sfz/kit/samples/x.wav") that do not exist yet. */
static bool _makeParents(char* full) {
  for (char* p = strchr(full + 3, '/'); p; p = strchr(p + 1, '/')) {
    *p = 0;
    const FRESULT r = f_mkdir(full);
    *p = '/';
    if (r != FR_OK && r != FR_EXIST) return false;
  }
  return true;
}

/* ONE FILE BEING WRITTEN, in pieces (writeBegin / writeMore / writeEnd) — the sd-card task only.
 * In PSRAM: a FIL and two long paths, the sd-card task's stack is 8 KB. */
struct Writer { FIL fil; char full[200]; char temp[208]; bool open; };
Writer* _w = nullptr;

static String _writeError(FRESULT r, const char* what) {
  if (_writeReset)
    return "la carte SD s'est remise a zero en ecrivant : son alimentation flanche sous le courant "
           "d'ecriture (module, fils, voir EXIGENCES_PCB) — fichier non ecrit, la SD reste lisible";
  return r == FR_DENIED ? String("carte SD pleine") : String(what) + " (FatFs " + String((int)r) + ")";
}

bool writeBegin(const char* path, String& reason) {
  if (!_ready || _pdrv == 0xFF || !path || path[0] != '/') { reason = "carte SD non montee"; return false; }
  if (!_w) _w = (Writer*)heap_caps_calloc(1, sizeof(Writer), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!_w) { reason = "memoire"; return false; }
  if (_w->open) { f_close(&_w->fil); f_unlink(_w->temp); _w->open = false; }
  _writeReset = false;
  snprintf(_w->full, sizeof _w->full, "%c:%s", (char)('0' + _pdrv), path);
  snprintf(_w->temp, sizeof _w->temp, "%s.part", _w->full);
  if (!_makeParents(_w->full)) { reason = "dossier impossible a creer"; return false; }
  /* WRITTEN BESIDE, THEN SWAPPED: a card pulled out half-way leaves a `.part` and the old file whole. */
  const FRESULT r = f_open(&_w->fil, _w->temp, FA_WRITE | FA_CREATE_ALWAYS);
  if (r != FR_OK) { reason = "creation refusee (FatFs " + String((int)r) + ")"; return false; }
  _w->open = true;
  _written = _written + 1;               // its folder may be new
  return true;
}

bool writeMore(const uint8_t* data, size_t n, String& reason) {
  if (!_w || !_w->open) { reason = "aucune ecriture ouverte"; return false; }
  size_t written = 0;
  FRESULT r = FR_OK;
  while (written < n && r == FR_OK) {
    const UINT step = (UINT)((n - written) < 16384 ? (n - written) : 16384);
    UINT wrote = 0;
    r = f_write(&_w->fil, data + written, step, &wrote);
    if (r == FR_OK && wrote != step) r = FR_DENIED;   // the card is full
    written += wrote;
    vTaskDelay(1);                                    // core 0's IDLE task
  }
  if (r == FR_OK) return true;
  f_close(&_w->fil); f_unlink(_w->temp); _w->open = false;
  reason = _writeError(r, "ecriture echouee");
  return false;
}

bool writeEnd(bool commit, String& reason) {
  if (!_w || !_w->open) { if (commit) reason = "aucune ecriture ouverte"; return !commit; }
  FRESULT r = commit ? f_sync(&_w->fil) : FR_OK;
  f_close(&_w->fil);
  _w->open = false;
  if (!commit || r != FR_OK) {
    f_unlink(_w->temp);
    if (commit) reason = _writeError(r, "ecriture echouee");
    return !commit;
  }
  r = f_unlink(_w->full);
  if (r != FR_OK && r != FR_NO_FILE) { f_unlink(_w->temp); reason = "remplacement refuse (FatFs " + String((int)r) + ")"; return false; }
  r = f_rename(_w->temp, _w->full);
  _written = _written + 1;                 // after the swap: a list read during it is stale
  if (r != FR_OK) { reason = "renommage echoue (FatFs " + String((int)r) + ")"; return false; }
  return true;
}

bool writeFile(const char* path, const uint8_t* data, size_t n, String& reason) {
  if (!writeBegin(path, reason)) return false;
  if (!writeMore(data, n, reason)) return false;
  return writeEnd(true, reason);
}
bool removeFile(const char* path, String& reason) {
  if (!_ready) { reason = "carte SD absente ou perdue"; return false; }
  char full[200];
  snprintf(full, sizeof full, "%c:%s", (char)('0' + _pdrv), path);
  const FRESULT r = f_unlink(full);
  _written = _written + 1;                 // its folder's list is stale
  if (r == FR_OK || r == FR_NO_FILE) return true;
  reason = "suppression refusee (FatFs " + String((int)r) + ")";
  return false;
}
bool writeReset() { return _writeReset; }
uint32_t blocksWritten() { return _blocksWritten; }
uint32_t lastWriteBusyUs() { return _lastBusyUs; }
int32_t lastWriteStatus() { return _lastStatus; }
uint32_t lastWriteSettleUs() { return _lastSettleUs; }
const char* lastWriteReinit() { return _lastReinit; }
uint32_t writeReinits() { return _reinits; }

bool listDir(const char* path, bool (*visit)(const char* name, bool dir, uint32_t size, void* ctx), void* ctx) {
  if (!_ready) return false;
  /* In PSRAM: a FILINFO holds a 256-byte long name, and the web task's stack is short. */
  struct Walk { FF_DIR d; FILINFO fi; char full[200]; };
  Walk* w = (Walk*)heap_caps_malloc(sizeof(Walk), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!w) return false;
  snprintf(w->full, sizeof w->full, "%c:%s", (char)('0' + _pdrv), path);
  bool ok = f_opendir(&w->d, w->full) == FR_OK;
  if (ok) {
    while (f_readdir(&w->d, &w->fi) == FR_OK && w->fi.fname[0])
      if (!visit(w->fi.fname, (w->fi.fattrib & AM_DIR) != 0, (uint32_t)w->fi.fsize, ctx)) break;
    f_closedir(&w->d);
  }
  heap_caps_free(w);
  return ok;
}

}  // namespace SdSpiDisk
