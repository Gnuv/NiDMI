#!/usr/bin/env python3
"""make_bank.py — TALK'S WORD BANK (MESURES §410-411): the words the card can say, in IMA ADPCM at 8 kHz.

    python3 make_bank.py                     -> TalkBank.h (beside this file)
    python3 make_bank.py --say "10.68.180.1" out.wav   the bank decoded, as the card would (a preview)

The voice is Flite's awb (CMU ARCTIC, Carnegie Mellon University's Language Technologies Institute, BSD-like
licence: see TalkBank.h's notice), rendered ONCE on the computer (`brew install flite`), 20 % slower than
Flite's default; the card carries only what this script keeps of it. Each word: low-passed and decimated to
8 kHz, trimmed (30 ms kept before, 60 ms after: the s of "six" stays), the bank normalised to one peak, then
coded in IMA ADPCM — 4 bits a sample, each word from a zero predictor, starting on a byte. Its sound, at
telephone quality: the LPC of §410 (12 bytes per 20 ms) lost the consonants, and with them the digits.
Chosen by ear by Gaël among Flite's voices and Piper's LJSpeech (§411). Pure Python: no numpy.
"""
import math
import os
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
SR = 8000
VOICE = "awb"
STRETCH = 1.2
PEAK = 0.9           # the bank's peak, full scale 1

LETTERS = {"a": "ay", "b": "bee", "c": "see", "d": "dee", "e": "ee", "f": "eff", "g": "jee", "h": "aitch",
           "i": "eye", "j": "jay", "k": "kay", "l": "el", "m": "em", "n": "en", "o": "oh", "p": "pee",
           "q": "cue", "r": "are", "s": "ess", "t": "tee", "u": "you", "v": "vee", "w": "double you",
           "x": "ex", "y": "why", "z": "zee"}
NUMBERS = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven",
           "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"]
TENS = ["twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"]
SIGNS = {"dot": "dot", "colon": "colon", "dash": "dash", "hundred": "hundred", "thousand": "thousand"}

# The bank's order: what TalkModule.h indexes — letters a..z, numbers 0..19, tens 20..90, the signs.
WORDS = [(k, v) for k, v in LETTERS.items()] + [(n, n) for n in NUMBERS] + [(t, t) for t in TENS] + list(SIGNS.items())


def render(text):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "w.wav")
        subprocess.run(["flite", "-voice", VOICE, "--setf", "duration_stretch=%g" % STRETCH, "-t", text, "-o", out], check=True)
        with wave.open(out) as w:
            assert w.getsampwidth() == 2 and w.getnchannels() == 1
            sr = w.getframerate()
            x = struct.unpack("<%dh" % w.getnframes(), w.readframes(w.getnframes()))
    return [v / 32768.0 for v in x], sr


def lowpass_taps(cut, sr, n=31):
    taps = []
    for i in range(n):
        m = i - (n - 1) / 2
        h = 2 * cut / sr if m == 0 else math.sin(2 * math.pi * cut / sr * m) / (math.pi * m)
        taps.append(h * (0.54 - 0.46 * math.cos(2 * math.pi * i / (n - 1))))
    s = sum(taps)
    return [t / s for t in taps]


def to_8k(x, sr):
    assert sr % SR == 0
    f = sr // SR
    taps = lowpass_taps(3600, sr)
    h = len(taps) // 2
    out = []
    for i in range(0, len(x), f):
        acc = 0.0
        for j, t in enumerate(taps):
            k = i + j - h
            if 0 <= k < len(x):
                acc += t * x[k]
        out.append(acc)
    return out


def write_wav(path, x, sr=SR):
    with wave.open(path, "w") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(v * 32767)))) for v in x))




def trim(x, thr=0.008):
    idx = [i for i, v in enumerate(x) if abs(v) > thr]
    if not idx:
        return x
    return x[max(0, idx[0] - int(0.03 * SR)):min(len(x), idx[-1] + int(0.06 * SR))]


# IMA ADPCM — TalkModule.h decodes with the same tables.
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
         107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
         876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
         4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
         22385, 24623, 27086, 29794, 32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]


def step(code, p, i):
    st = STEPS[i]
    diff = st >> 3
    if code & 4: diff += st
    if code & 2: diff += st >> 1
    if code & 1: diff += st >> 2
    p = max(-32768, min(32767, p - diff if code & 8 else p + diff))
    return p, max(0, min(88, i + INDEX[code & 7]))


def encode(x):
    """A word's samples (-1..1) → its codes, each the one whose decoding is nearest (the encoder decodes as it goes)."""
    p, i, codes = 0, 0, []
    for v in x:
        s = max(-32768, min(32767, int(round(v * 32767))))
        best = min(range(16), key=lambda c: abs(step(c, p, i)[0] - s))
        p, i = step(best, p, i)
        codes.append(best)
    return codes


def decode(codes):
    p, i, out = 0, 0, []
    for c in codes:
        p, i = step(c, p, i)
        out.append(p / 32768)
    return out


def bank():
    raw = []
    for key, text in WORDS:
        x, sr = render(text)
        raw.append((key, text, trim(to_8k(x, sr))))
    peak = max(abs(v) for _, _, x in raw for v in x)
    out = []
    for key, text, x in raw:
        out.append((key, text, encode([v * PEAK / peak for v in x])))
        print("  %-10s %5d samples" % (key, len(out[-1][2])), file=sys.stderr)
    return out


def header(words):
    data, index = [], []
    for key, text, codes in words:
        index.append((len(data), len(codes), key))
        c = codes + [0] * (len(codes) & 1)
        data += [c[k] | (c[k + 1] << 4) for k in range(0, len(c), 2)]
    lines = ["  " + ", ".join(str(v) for v in data[i:i + 24]) + "," for i in range(0, len(data), 24)]
    notice = open(os.path.join(HERE, "FLITE_NOTICE.txt")).read().rstrip()
    return """// TalkBank.h — GENERATED by make_bank.py (never edited by hand). Talk's words (MESURES §410-411): %d words,
// %d bytes of IMA ADPCM at 8 kHz (4 bits a sample, low nibble first; each word from a zero predictor, on a byte).
// In the FLASH (static const): read through the cache, no RAM taken.
//
// The voice is CMU Flite's awb (CMU ARCTIC), rendered %d %% slower, resampled, trimmed, normalised and coded in
// ADPCM by make_bank.py (a modification, marked as such). Flite's notice:
//
%s
#pragma once
#include <stdint.h>

namespace TalkBank {
static constexpr int RATE = %d;
// Word index: letters a..z (0-25), 0..19 (26-45), twenty..ninety (46-53), dot colon dash hundred thousand (54-58).
static constexpr int LETTER = 0, NUMBER = 26, TENS = 46, DOT = 54, COLON = 55, DASH = 56, HUNDRED = 57, THOUSAND = 58;
static constexpr int WORDS = %d;
static const uint32_t WORD[WORDS][2] = {   // first byte, samples
%s
};
static const int16_t STEPS[89] = { %s };
static const int8_t INDEX[8] = { %s };
static const uint8_t DATA[%d] = {
%s
};
}  // namespace TalkBank
""" % (len(words), len(data), round((STRETCH - 1) * 100),
       "\n".join("// " + l if l else "//" for l in notice.splitlines()), SR, len(words),
       "\n".join("  {%d, %d},  // %s" % ix for ix in index), ", ".join(map(str, STEPS)), ", ".join(map(str, INDEX)),
       len(data), "\n".join(lines))


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "--say":
        text, path = sys.argv[2], sys.argv[3]
        sys.path.insert(0, HERE)
        from talk_text import tokens, gap_after, PAUSE
        words = {k: decode(c) for k, _, c in bank()}
        toks = tokens(text)
        out = []
        for n, t in enumerate(toks):
            if t == " ":
                out += [0.0] * PAUSE
                continue
            nxt = next((x for x in toks[n + 1:] if x != " "), None)
            out += words[t.lstrip("+")] + [0.0] * gap_after(t.lstrip("+"), nxt)
        write_wav(path, out)
        print(path)
    else:
        words = bank()
        with open(os.path.join(HERE, "TalkBank.h"), "w") as f:
            f.write(header(words))
        print("TalkBank.h: %d words, %d bytes" % (len(words), sum((len(c) + 1) // 2 for _, _, c in words)))
