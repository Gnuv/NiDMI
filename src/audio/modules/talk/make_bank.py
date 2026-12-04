#!/usr/bin/env python3
"""make_bank.py — TALK'S WORD BANK (MESURES §410): the words the card can say, coded in LPC.

    python3 make_bank.py                     -> TalkBank.h (beside this file)
    python3 make_bank.py --say "10.68.180.1" out.wav   the bank decoded, as the card would (a preview)

The voice is Flite's kal16 (CMU, Carnegie Mellon University's Language Technologies Institute, BSD-like
licence: see TalkBank.h's notice), rendered ONCE on the computer (`brew install flite`); the card carries
only what this script keeps of it. Each word: trimmed, low-passed and decimated to 8 kHz, then cut in 20 ms
frames, each frame twelve bytes — its level (0.4 dB steps, 0 = silence), its pitch period in 8 kHz samples
(0 = unvoiced) and the ten reflection coefficients of a 10th-order LPC lattice (×127). The decoder — the card's
TalkModule.h, and decode() here — drives that lattice with pulses or noise: the robotic voice of a
Speak & Spell, intelligible for letters and numbers. Pure Python: no numpy.
"""
import math
import os
import random
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
SR = 8000
FRAME = 160          # 20 ms
WIN = 240            # 30 ms analysis window
ORDER = 10
PRE = 0.9            # pre-emphasis (the decoder takes it back)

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
        subprocess.run(["flite", "-voice", "kal16", "-t", text, "-o", out], check=True)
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


def trim(x, thr=0.01):
    idx = [i for i, v in enumerate(x) if abs(v) > thr]
    if not idx:
        return x
    a, b = max(0, idx[0] - 80), min(len(x), idx[-1] + 160)
    return x[a:b]


def levinson(r):
    """Reflection coefficients and the prediction error, from autocorrelations r[0..ORDER]."""
    a = [0.0] * (ORDER + 1)
    k = [0.0] * ORDER
    err = r[0]
    for i in range(1, ORDER + 1):
        if err <= 1e-12:
            break
        acc = r[i] - sum(a[j] * r[i - j] for j in range(1, i))
        ki = acc / err
        ki = max(-0.995, min(0.995, ki))
        k[i - 1] = ki
        na = a[:]
        na[i] = ki
        for j in range(1, i):
            na[j] = a[j] - ki * a[i - j]
        a = na
        err *= (1 - ki * ki)
    return k, err


def pitch(seg):
    """The period (8 kHz samples, 20..160: 50-400 Hz) when the segment is voiced, else 0."""
    e0 = sum(v * v for v in seg)
    if e0 < 1e-6:
        return 0
    best, lag = 0.0, 0
    for L in range(20, 161):
        n = len(seg) - L
        if n < 40:
            break
        c = sum(seg[i] * seg[i + L] for i in range(n))
        e = math.sqrt(sum(seg[i] ** 2 for i in range(n)) * sum(seg[i + L] ** 2 for i in range(n))) or 1e-9
        if c / e > best:
            best, lag = c / e, L
    return lag if best > 0.4 else 0


def encode(x):
    pe = [x[0]] + [x[i] - PRE * x[i - 1] for i in range(1, len(x))]
    w = [0.54 - 0.46 * math.cos(2 * math.pi * i / (WIN - 1)) for i in range(WIN)]
    w2 = sum(v * v for v in w)
    frames = []
    for start in range(0, max(1, len(x) - FRAME), FRAME):
        a = start + FRAME // 2 - WIN // 2
        seg = [(pe[a + i] if 0 <= a + i < len(pe) else 0.0) * w[i] for i in range(WIN)]
        r = [sum(seg[i] * seg[i + l] for i in range(WIN - l)) for l in range(ORDER + 1)]
        k, err = levinson(r)
        rms = math.sqrt(max(err, 0.0) / w2)
        db = 20 * math.log10(max(rms, 1e-9) * 32768)
        level = 0 if db < 6 else max(1, min(255, round(db * 2.5)))
        raw = [(x[a + i] if 0 <= a + i < len(x) else 0.0) for i in range(WIN)]
        p = pitch(raw) if level else 0
        frames.append([level, p] + [max(-127, min(127, round(v * 127))) for v in k])
    while frames and frames[-1][0] == 0:
        frames.pop()
    return frames


def decode(frames, seed=1):
    """What the card plays (TalkModule.h), at 8 kHz: the lattice driven by pulses or noise, interpolated."""
    rnd = random.Random(seed)
    b = [0.0] * (ORDER + 1)
    out, phase, de = [], 0, 0.0
    prev = None
    for f in frames:
        for n in range(FRAME):
            t = n / FRAME
            cur = f if prev is None else [prev[i] + (f[i] - prev[i]) * t for i in range(len(f))]
            level, per = cur[0], f[1]
            g = 0.0 if f[0] == 0 else 10 ** (level / 2.5 / 20) / 32768
            k = [v / 127.0 for v in cur[2:]]
            if per:
                phase += 1
                e = math.sqrt(per) if phase >= per else 0.0
                if phase >= per:
                    phase = 0
            else:
                e = (rnd.random() * 2 - 1) * 1.732
            # The all-pole lattice, from the analysis's reflection coefficients (Levinson's sign):
            # f(i-1) = f(i) + k(i)·b(i-1)[n-1];  b(i)[n] = b(i-1)[n-1] − k(i)·f(i-1)[n];  b(0) = f(0) = the sample.
            u = e * g
            for i in range(ORDER, 0, -1):
                u = u + k[i - 1] * b[i - 1]
                b[i] = b[i - 1] - k[i - 1] * u
            b[0] = u
            de = u + PRE * de
            out.append(de)
        prev = f
    return out


def write_wav(path, x, sr=SR):
    with wave.open(path, "w") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(v * 32767)))) for v in x))


def bank():
    out = []
    for key, text in WORDS:
        x, sr = render(text)
        f = encode(trim(to_8k(x, sr)))
        out.append((key, text, f))
        print("  %-10s %3d frames" % (key, len(f)), file=sys.stderr)
    return out


def header(words):
    data, index = [], []
    for key, text, f in words:
        index.append((len(data) // 12, len(f), key))
        for fr in f:
            data += [fr[0], fr[1]] + [v & 0xFF for v in fr[2:]]
    lines = []
    for i in range(0, len(data), 24):
        lines.append("  " + ", ".join(str(v) for v in data[i:i + 24]) + ",")
    notice = open(os.path.join(HERE, "FLITE_NOTICE.txt")).read().rstrip()
    return """// TalkBank.h — GENERATED by make_bank.py (never edited by hand). Talk's words (MESURES §410): %d words,
// %d frames of 12 bytes (20 ms each at 8 kHz): level, pitch period, ten reflection coefficients (x127).
// In the FLASH (static const): read through the cache, no RAM taken.
//
// The voice is CMU Flite's kal16, analysed and re-coded in LPC by make_bank.py (a modification, marked
// as such). Flite's notice:
//
%s
#pragma once
#include <stdint.h>

namespace TalkBank {
static constexpr int FRAME_BYTES = 12;
static constexpr int ORDER = 10;
static constexpr int RATE = %d;
static constexpr int FRAME = %d;           // samples a frame
static constexpr float PRE = %.2ff;        // the de-emphasis the decoder applies
// Word index: letters a..z (0-25), 0..19 (26-45), twenty..ninety (46-53), dot colon dash hundred thousand (54-58).
static constexpr int LETTER = 0, NUMBER = 26, TENS = 46, DOT = 54, COLON = 55, DASH = 56, HUNDRED = 57, THOUSAND = 58;
static constexpr int WORDS = %d;
static const uint16_t WORD[WORDS][2] = {   // first frame, frames
%s
};
static const uint8_t DATA[%d] = {
%s
};
}  // namespace TalkBank
""" % (len(words), len(data) // 12, "\n".join("// " + l if l else "//" for l in notice.splitlines()),
       SR, FRAME, PRE, len(words),
       "\n".join("  {%d, %d},  // %s" % ix for ix in index), len(data), "\n".join(lines))


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "--say":
        text, path = sys.argv[2], sys.argv[3]
        sys.path.insert(0, HERE)
        words = {k: f for k, _, f in bank()}
        from talk_text import tokens
        seq = []
        for t in tokens(text):
            seq += (words[t] if t != " " else [[0, 0] + [0] * 10] * 6) + [[0, 0] + [0] * 10] * 3
        write_wav(path, decode(seq))
        print(path)
    else:
        words = bank()
        with open(os.path.join(HERE, "TalkBank.h"), "w") as f:
            f.write(header(words))
        print("TalkBank.h: %d words, %d bytes" % (len(words), sum(len(f) for _, _, f in words) * 12))
