#!/usr/bin/env python3
"""HEAR A MODULE ON THE COMPUTER: an instrument module (or an effect, fed a saw) played into a WAV, with what an ear
would check first — its pitch, its level, whether it falls silent.

    python3 scripts/modules/render.py <id> [name=value,…] [--notes 48,60,72] [--hold 0.8] [--gap 0.5] [--rate 44100]
                                      [--data file] [-o out.wav]

One note at a time, each on its own line: its level, its pitch by autocorrelation (`cents`: how far from the note),
the centre of its spectrum, and what is left at the end of the gap. A module that hears the MIDI messages themselves
(Module.h, MIDI_PARAM) is sent notes on channel 1. Nothing here judges: check-module.py does."""
import argparse
import json
import math
import os
import struct
import subprocess
import sys
import tempfile
import wave

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(__file__))
import modulelib as ml  # noqa: E402

SRC = r'''
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Module.h"
#include "FaustModule.h"
#include "@ID@/@HEADER@"
using namespace Modules;
const Param P[] = { @PARAMS@ };
using Ops = @OPS@;
const Module M = {"@ID@", "@PREFIX@", P, @NP@, Ops::bytes(), Ops::create, Ops::compute, Ops::clear, Ops::set, @ROLE@, @OUTS@, 1, 8,
                  @NOTE@, nullptr, 0, nullptr, @IDLE@};
static std::vector<char> blob;
extern "C" const void* nidmi_inst_data(uint32_t* n) { if (n) *n = (uint32_t)blob.size(); return blob.empty() ? nullptr : blob.data(); }
extern "C" void nidmi_midi_out(int, int, int) {}
int main(int c, char** v) {   // rate hold gap data note…
  const int rate = atoi(v[1]), hold = (int)(atof(v[2]) * rate), gap = (int)(atof(v[3]) * rate);
  if (v[4][0]) if (FILE* f = fopen(v[4], "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f))) blob.insert(blob.end(), b, b + n); fclose(f); }
  void* mem = malloc(M.bytes + 16); memset(mem, 0xA5, M.bytes);
  void* h = M.create((void*)(((uintptr_t)mem + 15) & ~(uintptr_t)15), rate, M);
  const float now[] = { @NOW@ };
  int midi = -1;
  for (int k = 0; k < M.paramCount; k++) if (!strcmp(P[k].id, MIDI_PARAM)) midi = k; else M.set(h, k, now[k]);
  static float inL[128], inR[128], L[128], R[128]; float* in[2] = {inL, inR}; float* out[2] = {L, R};
  float phase = 0;
  for (int k = 5; k < c; k++) {
    const float n = atof(v[k]), hz = 440.0f * powf(2.0f, (n - 69) / 12);
    const bool fx = M.role == FX_ROLE;
    if (!fx) { if (midi >= 0) M.set(h, midi, midiPacked(0x90, (uint8_t)n, @VEL@)); else M.note(h, hz, 1, @VEL@ / 127.0f); }
    for (int at = 0, off = 0; at < hold + gap; at += 128) {
      if (at >= hold && !off) { off = 1; if (!fx) { if (midi >= 0) M.set(h, midi, midiPacked(0x80, (uint8_t)n, 0)); else M.note(h, hz, 0, 0); } }
      for (int i = 0; i < 128; i++) { phase += hz / rate; phase -= (int)phase; inL[i] = inR[i] = fx && !off ? 0.3f * (2 * phase - 1) : 0; }
      M.compute(h, 128, in, out);
      if (M.idle) M.idle(h);
      for (int i = 0; i < 128; i++) { float s[2] = {L[i], M.outputs == 2 ? R[i] : L[i]}; fwrite(s, 4, 2, stdout); }
    }
  }
}
'''


def main():
    a = argparse.ArgumentParser()
    a.add_argument("id")
    a.add_argument("settings", nargs="?", default="")
    a.add_argument("--notes", default="36,48,60,72,84")
    a.add_argument("--hold", type=float, default=0.8)
    a.add_argument("--gap", type=float, default=0.6)
    a.add_argument("--rate", type=int, default=44100)
    a.add_argument("--velocity", type=int, default=100)
    a.add_argument("--data", default="")
    a.add_argument("--quiet", action="store_true")
    a.add_argument("-o", "--out")
    o = a.parse_args()
    m = ml.load(o.id)
    folder = os.path.join(ml.MODULES_DIR, o.id)
    asked = dict(x.split("=") for x in o.settings.split(",") if x)
    for k in asked:
        if k not in [p["id"] for p in m["params"]]:
            raise SystemExit("pas de réglage « %s » : %s" % (k, ", ".join(p["id"] for p in m["params"])))
    f = lambda v: repr(float(v)) + "f"
    inst = m["role"] == "inst"
    src = SRC
    for k, v in {"ID": o.id, "HEADER": m["header"], "PREFIX": m["prefix"], "NP": str(len(m["params"])), "VEL": str(o.velocity),
                 "OPS": "FaustModule<%s>" % m["class"] if m["kind"] == "faust" else m["class"],
                 "ROLE": "INST_ROLE" if inst else "FX_ROLE", "OUTS": str(int(m.get("outputs", 2))),
                 "NOTE": "Ops::note" if inst else "nullptr", "IDLE": "Ops::idle" if m.get("background") else "nullptr",
                 "NOW": ", ".join(f(asked.get(p["id"], p["def"])) for p in m["params"]),
                 "PARAMS": ", ".join("{%s, %s, %s, %s, %s, %s, false}" % (json.dumps(p["id"]), json.dumps(ml.card_name(m, p)),
                                     json.dumps(p["zone"]) if p.get("zone") else "nullptr", f(p["def"]), f(p["min"]), f(p["max"]))
                                     for p in m["params"])}.items():
        src = src.replace("@%s@" % k, v)
    with tempfile.TemporaryDirectory() as tmp:
        open(os.path.join(tmp, "r.cpp"), "w").write(src)
        exe = os.path.join(tmp, "r")
        inc = ["-I", folder, "-I", ml.STMLIB_ROOT, "-DTEST"] if m.get("stmlib") else []
        r = subprocess.run(["c++", "-std=c++17", "-O2", "-w", "-I", ml.MODULES_DIR] + inc + ["-o", exe, os.path.join(tmp, "r.cpp")]
                           + ml.sources(m, folder), capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(r.stderr[-3000:])
        notes = o.notes.split(",")
        raw = subprocess.run([exe, str(o.rate), str(o.hold), str(o.gap), o.data] + notes, capture_output=True, check=True).stdout
    import array
    x = array.array("f", raw)
    if o.out:
        with wave.open(o.out, "wb") as w:
            w.setnchannels(2); w.setsampwidth(2); w.setframerate(o.rate)
            w.writeframes(array.array("h", (int(max(-1.0, min(1.0, v)) * 32767) for v in x)).tobytes())
    if o.quiet:
        return
    per = len(x) // 2 // len(notes)
    print("%5s %7s %7s %8s %8s %8s" % ("note", "peak", "rms", "cents", "centre", "left"))
    for k, n in enumerate(notes):
        s = [0.5 * (x[2 * i] + x[2 * i + 1]) for i in range(k * per, (k + 1) * per)]
        a0, a1 = int(0.15 * o.hold * o.rate), int(0.95 * o.hold * o.rate)
        a1 = min(a1, a0 + 12000)
        mean = sum(s[a0:a1]) / (a1 - a0)
        b = [v - mean for v in s[a0:a1]]
        e = sum(v * v for v in b)
        hz = 440 * 2 ** ((float(n) - 69) / 12)
        # The best period within a fourth of the note's, read over as many periods as the hold gives.
        many = max(1, int(3000 / (o.rate / hz)))
        cents = "-"
        if e > 1e-9:
            def corr(lag):
                return sum(b[i] * b[i + lag] for i in range(0, len(b) - lag, 2)) / (len(b) - lag)
            lo, hi = int(o.rate / hz / 1.33), int(o.rate / hz * 1.33) + 2
            one = max(range(lo, hi), key=corr)
            far = max(range(max(1, int((one - 0.6) * many)), int((one + 0.6) * many) + 2), key=corr)
            c = [corr(far + d) for d in (-1, 0, 1)]
            d = 0.5 * (c[0] - c[2]) / (c[0] - 2 * c[1] + c[2]) if c[0] - 2 * c[1] + c[2] else 0
            cents = "%+.0f" % (1200 * math.log2(o.rate / ((far + d) / many) / hz)) if c[1] > 0.3 * e / len(b) else "?"
        slope = sum((b[i] - b[i - 1]) ** 2 for i in range(1, len(b)))
        centre = o.rate / math.pi * math.asin(min(1.0, 0.5 * math.sqrt(slope / e))) if e > 1e-12 else 0
        print("%5s %7.3f %7.4f %8s %8.0f %8.5f" % (n, max(map(abs, s)), math.sqrt(e / len(b)), cents, centre,
              max(map(abs, s[-int(0.05 * o.rate):]))))


if __name__ == "__main__":
    main()
