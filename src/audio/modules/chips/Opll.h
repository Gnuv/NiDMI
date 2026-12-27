#pragma once
/* One channel of the YM2413 (OPLL, « MSX-Music »): two operators, from emu2413 1.7.1 by Mitsutaka Okazaki (MIT:
 * LICENSE.emu2413) — its tables, its phase and envelope generators step by step, at the chip's own 49 716 Hz. The nine
 * channels, the rhythm mode, the registers and the rate converter are left out: a voice of the card is a channel. */
#include <stdint.h>
#include <string.h>

namespace opll {

constexpr float RATE = 49716.0f;
/* round((2^(x / 256) - 1) * 1024) */
constexpr uint16_t EXP[256] = {
    0, 3, 6, 8, 11, 14, 17, 20, 22, 25, 28, 31, 34, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66,
    69, 72, 75, 78, 81, 84, 87, 90, 93, 96, 99, 102, 105, 108, 111, 114, 117, 120, 123, 126, 130, 133, 136, 139,
    142, 145, 148, 152, 155, 158, 161, 164, 168, 171, 174, 177, 181, 184, 187, 190, 194, 197, 200, 204, 207, 210, 214, 217,
    220, 224, 227, 231, 234, 237, 241, 244, 248, 251, 255, 258, 262, 265, 268, 272, 276, 279, 283, 286, 290, 293, 297, 300,
    304, 308, 311, 315, 318, 322, 326, 329, 333, 337, 340, 344, 348, 352, 355, 359, 363, 367, 370, 374, 378, 382, 385, 389,
    393, 397, 401, 405, 409, 412, 416, 420, 424, 428, 432, 436, 440, 444, 448, 452, 456, 460, 464, 468, 472, 476, 480, 484,
    488, 492, 496, 501, 505, 509, 513, 517, 521, 526, 530, 534, 538, 542, 547, 551, 555, 560, 564, 568, 572, 577, 581, 585,
    590, 594, 599, 603, 607, 612, 616, 621, 625, 630, 634, 639, 643, 648, 652, 657, 661, 666, 670, 675, 680, 684, 689, 693,
    698, 703, 708, 712, 717, 722, 726, 731, 736, 741, 745, 750, 755, 760, 765, 770, 774, 779, 784, 789, 794, 799, 804, 809,
    814, 819, 824, 829, 834, 839, 844, 849, 854, 859, 864, 869, 874, 880, 885, 890, 895, 900, 906, 911, 916, 921, 927, 932,
    937, 942, 948, 953, 959, 964, 969, 975, 980, 986, 991, 996, 1002, 1007, 1013, 1018,
};
/* round(-log2(sin((x + 0.5) * pi / 512)) * 256), a quarter */
constexpr uint16_t SIN[256] = {
    2137, 1731, 1543, 1419, 1326, 1252, 1190, 1137, 1091, 1050, 1013, 979, 949, 920, 894, 869, 846, 825, 804, 785, 767, 749, 732, 717,
    701, 687, 672, 659, 646, 633, 621, 609, 598, 587, 576, 566, 556, 546, 536, 527, 518, 509, 501, 492, 484, 476, 468, 461,
    453, 446, 439, 432, 425, 418, 411, 405, 399, 392, 386, 380, 375, 369, 363, 358, 352, 347, 341, 336, 331, 326, 321, 316,
    311, 307, 302, 297, 293, 289, 284, 280, 276, 271, 267, 263, 259, 255, 251, 248, 244, 240, 236, 233, 229, 226, 222, 219,
    215, 212, 209, 205, 202, 199, 196, 193, 190, 187, 184, 181, 178, 175, 172, 169, 167, 164, 161, 159, 156, 153, 151, 148,
    146, 143, 141, 138, 136, 134, 131, 129, 127, 125, 122, 120, 118, 116, 114, 112, 110, 108, 106, 104, 102, 100, 98, 96,
    94, 92, 91, 89, 87, 85, 83, 82, 80, 78, 77, 75, 74, 72, 70, 69, 67, 66, 64, 63, 62, 60, 59, 57,
    56, 55, 53, 52, 51, 49, 48, 47, 46, 45, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 31, 30,
    29, 28, 27, 26, 25, 24, 23, 23, 22, 21, 20, 20, 19, 18, 17, 17, 16, 15, 15, 14, 13, 13, 12, 12,
    11, 10, 10, 9, 9, 8, 8, 7, 7, 7, 6, 6, 5, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2,
    2, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0,
};
/* The fifteen instruments of its ROM, violin to electric guitar. */
constexpr uint8_t ROM[15][8] = {
    {0x71, 0x61, 0x1e, 0x17, 0xd0, 0x78, 0x00, 0x17},
    {0x13, 0x41, 0x1a, 0x0d, 0xd8, 0xf7, 0x23, 0x13},
    {0x13, 0x01, 0x99, 0x00, 0xf2, 0xc4, 0x21, 0x23},
    {0x11, 0x61, 0x0e, 0x07, 0x8d, 0x64, 0x70, 0x27},
    {0x32, 0x21, 0x1e, 0x06, 0xe1, 0x76, 0x01, 0x28},
    {0x31, 0x22, 0x16, 0x05, 0xe0, 0x71, 0x00, 0x18},
    {0x21, 0x61, 0x1d, 0x07, 0x82, 0x81, 0x11, 0x07},
    {0x33, 0x21, 0x2d, 0x13, 0xb0, 0x70, 0x00, 0x07},
    {0x61, 0x61, 0x1b, 0x06, 0x64, 0x65, 0x10, 0x17},
    {0x41, 0x61, 0x0b, 0x18, 0x85, 0xf0, 0x81, 0x07},
    {0x33, 0x01, 0x83, 0x11, 0xea, 0xef, 0x10, 0x04},
    {0x17, 0xc1, 0x24, 0x07, 0xf8, 0xf8, 0x22, 0x12},
    {0x61, 0x50, 0x0c, 0x05, 0xd2, 0xf5, 0x40, 0x42},
    {0x01, 0x01, 0x55, 0x03, 0xe9, 0x90, 0x03, 0x02},
    {0x41, 0x41, 0x89, 0x03, 0xf1, 0xe4, 0xc0, 0x13},
};
constexpr uint8_t STEP[4][8] = {{0, 1, 0, 1, 0, 1, 0, 1}, {0, 1, 0, 1, 1, 1, 0, 1}, {0, 1, 1, 1, 0, 1, 1, 1}, {0, 1, 1, 1, 1, 1, 1, 1}};
constexpr uint8_t MULT[16] = {1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 20, 24, 24, 30, 30};
constexpr uint8_t KSL[16] = {0, 48, 64, 74, 80, 86, 90, 94, 96, 100, 102, 104, 106, 108, 110, 112};   // 3/16 dB each
constexpr int8_t PM[8][8] = {{0, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 1, 0, 0, 0, -1, 0}, {0, 1, 2, 1, 0, -1, -2, -1}, {0, 1, 3, 1, 0, -1, -3, -1},
                             {0, 2, 4, 2, 0, -2, -4, -2}, {0, 2, 5, 2, 0, -2, -5, -2}, {0, 3, 6, 3, 0, -3, -6, -3}, {0, 3, 7, 3, 0, -3, -7, -3}};
constexpr int MUTE = 127, HELD_MAX = 123;

enum Stage : uint8_t { ATTACK, DECAY, SUSTAIN, RELEASE, DAMP };

struct Slot {
  uint8_t am, pm, eg, kr, ml, kl, tl, half, fb, ar, dr, sl, rr;       // its instrument
  uint8_t stage, shift, high, low, rks;
  int     out, tll;
  int32_t phase;
  int     was[2];

  static int min15(int v) { return v > 15 ? 15 : v; }
  void rate(bool carrier, bool key) {
    int r;
    switch (stage) {
      case ATTACK: r = ar; break;
      case DECAY: r = dr; break;
      case SUSTAIN: r = eg ? 0 : rr; break;
      case RELEASE: r = eg ? rr : 7; break;
      default: r = 12;
    }
    if (!carrier && !key) r = 0;                                      // the modulator holds once the key is up
    if (!r) { high = low = shift = 0; return; }
    high = (uint8_t)min15(r + (rks >> 2)); low = rks & 3;
    shift = stage == ATTACK ? (high > 0 && high < 12 ? 13 - high : 0) : (high < 13 ? 13 - high : 0);
  }
  int attackStep(uint32_t c) const {
    if (high >= 12 && high <= 14) return 16 - high - STEP[low][(c & 0xC) >> 1];
    if (high == 0 || high == 15) return 0;
    return STEP[low][(c >> shift) & 7] ? 4 : 0;
  }
  int decayStep(uint32_t c) const {
    if (high == 0) return 0;
    if (high == 13) return STEP[low][((c & 0xC) >> 1) | (c & 1)];
    if (high == 14) return STEP[low][(c & 0xC) >> 1] + 1;
    if (high == 15) return 2;
    return STEP[low][(c >> shift) & 7];
  }
  int wave(int at, int lfo) const {
    if (out > HELD_MAX) return 0;
    at &= 1023;
    if (half && at >= 512) return 0;
    const int q = at & 511, h = SIN[q < 256 ? q : 511 - q];
    int att = out + tll + (am ? lfo : 0);
    if (att > MUTE) att = MUTE;
    const int i = h + (att << 4), v = (EXP[(i & 255) ^ 255] + 1024) >> (i >> 8);
    return (at >= 512 ? ~v : v) * 2;
  }
};

struct Channel {
  Slot     s[2];                                                      // modulator, carrier
  uint32_t counter, amAt;
  uint8_t  instrument;
  bool     key;
  int      fnum, block;

  void clear() {
    memset(this, 0, sizeof *this);
    instrument = 255;
    for (Slot& x : s) { x.stage = RELEASE; x.out = MUTE; }
    block = 4; fnum = 290;
  }
  void load(uint8_t n) {
    if (n == instrument || n > 14) return;
    instrument = n;
    const uint8_t* r = ROM[n];
    for (int i = 0; i < 2; i++) {
      Slot& x = s[i];
      x.am = r[i] >> 7; x.pm = r[i] >> 6 & 1; x.eg = r[i] >> 5 & 1; x.kr = r[i] >> 4 & 1; x.ml = r[i] & 15;
      x.kl = r[2 + i] >> 6; x.tl = i ? 0 : r[2] & 63; x.half = r[3] >> (3 + i) & 1; x.fb = i ? 0 : r[3] & 7;
      x.ar = r[4 + i] >> 4; x.dr = r[4 + i] & 15; x.sl = r[6 + i] >> 4; x.rr = r[6 + i] & 15;
    }
    tune();
  }
  /* The chip's own steps of pitch: 9 bits and an octave. */
  void pitch(float hz) {
    int f = (int)(hz * (524288.0f / RATE) + 0.5f), b = 0;
    while (f > 511 && b < 7) { f = (f + 1) >> 1; b++; }
    if (f > 511) f = 511;
    if (f == fnum && b == block) return;
    fnum = f; block = b; tune();
  }
  void tune() {
    for (int i = 0; i < 2; i++) {
      Slot& x = s[i];
      const int above = KSL[fnum >> 5] - 16 * (7 - block);
      x.tll = (x.kl && above > 0 ? (int)((float)((above * 3 >> 3) >> (3 - x.kl)) * 2.66666667f) : 0) + 2 * x.tl;
      x.rks = (uint8_t)(x.kr ? block * 2 + (fnum >> 8) : block >> 1);
      x.rate(i, key);
    }
  }
  void gate(bool on) {
    if (on) for (int i = 0; i < 2; i++) { key = true; s[i].stage = DAMP; s[i].rate(i, true); }
    else if (key) { key = false; s[1].stage = RELEASE; s[0].rate(false, false); s[1].rate(true, false); }
  }
  bool silent() const { return !key && s[1].out > HELD_MAX; }

  void envelope(Slot& x, bool carrier) {
    if ((x.stage == SUSTAIN || x.stage == RELEASE) && (x.out >= MUTE || x.high == 0)) return;
    const uint32_t c = counter, mask = (1u << x.shift) - 1;
    if (x.stage == ATTACK) {
      if (x.out > 0 && x.high > 0 && (c & mask & ~3u) == 0) {
        const int k = x.attackStep(c);
        if (k > 0) { x.out -= (x.out >> k) + 1; if (x.out < 0) x.out = 0; }
      }
    } else if ((x.stage != DECAY || (x.out >> 3) != x.sl) && x.high > 0 && (c & mask) == 0) {
      x.out += x.decayStep(c);
      if (x.out > MUTE) x.out = MUTE;
    }
    const uint8_t from = x.stage;
    if (x.stage == DAMP) {
      if (x.out >= HELD_MAX && (c & mask) == 0) {
        if (x.ar + (x.rks >> 2) >= 15) { x.stage = DECAY; x.out = 0; } else x.stage = ATTACK;
        if (carrier) s[0].phase = s[1].phase = 0;
      }
    } else if (x.stage == ATTACK && x.out == 0) x.stage = DECAY;
    else if (x.stage == DECAY && (x.out >> 3) == x.sl) x.stage = SUSTAIN;
    if (x.stage != from) x.rate(carrier, key);
  }
  /* One sample of the chip, ±1. */
  float next() {
    counter++; amAt++;
    int lfo = (int)(amAt >> 6) % 210;                                 // 0 up to 13, and back: the depth of its tremolo
    lfo = lfo < 104 ? lfo >> 3 : (lfo < 107 ? 13 : (210 - lfo) >> 3);
    for (int i = 0; i < 2; i++) {
      Slot& x = s[i];
      envelope(x, i);
      const int pm = x.pm ? PM[fnum >> 6 & 7][counter >> 10 & 7] : 0;
      x.phase = (x.phase + ((((fnum * 2 + pm) * MULT[x.ml]) << block) >> 2)) & 524287;
    }
    Slot &m = s[0], &c = s[1];
    const int fb = m.fb ? (m.was[0] + m.was[1]) >> (9 - m.fb) : 0;
    m.was[1] = m.was[0]; m.was[0] = m.wave((m.phase >> 9) + fb, lfo);
    c.was[1] = c.was[0]; c.was[0] = c.wave((c.phase >> 9) + 2 * (m.was[0] >> 1), lfo);
    return (float)c.was[0] * (1.0f / 4095.0f);
  }
};

}  // namespace opll
