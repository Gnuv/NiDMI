#!/usr/bin/env python3
"""A Pure Data patch becomes a module of the card, through Heavy (hvcc) — nothing else to write. An effect
([adc~] … [dac~]) or an INSTRUMENT: one voice, no [adc~], played by [notein]. It is played by Pure Data's own MIDI
objects — [notein], [ctlin], [bendin], [pgmin], [midiin]…, it sends by [noteout], [ctlout], [midiout]… out of the card —
and SET by its receivers, below: what the rack shows. Which patch is polyphonic: midi_of().

    python3 scripts/modules/import-heavy.py <patch.pd> <id> [--prefix ec] [--label "Echo"] [--family delay]
            [--license mit] [--author "…"] [--voices 4] [--paths <folder of abstractions>…] [--pool 4]

-> src/audio/modules/<id>/ : the patch and its abstractions, Heavy's code (heavy/), the adapter
(scripts/modules/heavy/), the class and module.json. The settings are the patch's receivers:
[r cutoff @hv_param 20 20000 1200] — lowest, highest, default. Imported again, a module keeps what was written
by hand in its module.json: labels, units, scales, options, faceplate, provenance.

The compiler: ~/Applications/hvcc/bin/python, or HVCC=<the python of hvcc's venv>. hvcc is GPL: a tool beside
NiDMI, never shipped with it; what it writes here is the patch's author's, over a runtime under ISC — hvcc's
default notice on the generated files asks for a "powered by heavy" logo on every product: --copyright, always
given here, replaces it, as hvcc provides.

The memory the module needs is MEASURED: the patch is compiled and played on this computer, then its class is
written with that size. Prints JSON on its last line ({"ok":…, "id":…, "errors":[…]})."""
import argparse
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True   # no __pycache__ in the repositories
sys.path.insert(0, os.path.dirname(__file__))
import modulelib as ml  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ADAPTER = os.path.join(HERE, "heavy")
HVCC = os.environ.get("HVCC", os.path.expanduser("~/Applications/hvcc/bin/python"))
REPLACED = {"HvMessagePool.c", "HvMessageQueue.c", "HvTable.c"}   # the adapter's own (HeavyAdapter.h says why)
MIDI_IN = {o: "__hv_" + o for o in ("notein", "ctlin", "bendin", "touchin", "polytouchin", "pgmin", "midiin", "midirealtimein")}
CHANNEL_AT = {"notein": 1, "ctlin": 2, "bendin": 1, "touchin": 1, "polytouchin": 1, "pgmin": 1}   # which argument is a channel
MIDI_OUT = {o: "__hv_" + o for o in ("noteout", "ctlout", "bendout", "touchout", "polytouchout", "pgmout", "midiout")}
MEMORY_MAX = 1024 * 1024        # check-module.py's limit for one module
WIPE_IN_CLEAR = 8 * 1024        # past this many bytes of delay lines, the background wipes them
WEB_ROOM = 700 * 1024           # what build-web.py's 1 MB leaves a module
# hvcc draws its objects' names and its noises' seeds at random: the same patch must give the same code (the
# fingerprint of the browser's build). Its own command, with a chance that starts from the same point.
RUN_HVCC = """
import random, runpy, sys
made, Drawn = [0], random.Random
def fixed(*a):
    made[0] += 1
    return Drawn(*a) if a else Drawn(made[0])
random.Random = fixed
random.seed(0)
sys.argv[0] = "hvcc"
runpy.run_module("hvcc.main", run_name="__main__")
"""


class Refused(Exception):
    pass


def midi_of(files, role):
    """What the patch hears and says of MIDI. (ONE instance?, [(parameter of module.json, its code in the adapter)]).

    AN INSTRUMENT that only hears its notes, their expressions, a program and numbered controllers is POLYPHONIC: each
    voice is an instance of the patch. The card sets "bend", "pressure" and "slide" voice by voice (MESURES §459, §462),
    "program" for all; the app sends the CC "cc" of each to it.
    Any other patch that speaks MIDI is ONE instance, as in Pure Data, always running, given the messages themselves
    (Module.h, MIDI_PARAM): an effect; one that sends MIDI, counts the clock, reads bytes, or chooses its channel."""
    found, ccs, one = set(), set(), False
    for f in files:
        for words, _, _ in boxes(f):
            o, args = words[0], words[1:]
            if o in MIDI_OUT:
                one = True
            if o not in MIDI_IN:
                continue
            found.add(o)
            at = CHANNEL_AT.get(o)
            if at is None or role == "fx" or len(args) >= at and args[at - 1] != "0":
                one = True                       # midiin, midirealtimein; a channel, written or by its abstraction
            if o == "ctlin":
                if args and re.match(r"^\d+$", args[0]) and int(args[0]) <= 127:
                    ccs.add(int(args[0]))
                else:
                    one = True
    if one:
        return True, [({"id": "midi", "label": "MIDI", "min": 0, "max": 16777215, "def": 0, "step": 1}, 10)]
    out = []
    if "bendin" in found:
        out.append(({"id": "bend", "label": "Bend", "min": -1, "max": 1, "def": 0, "step": 0.01}, 1))
    if found & {"touchin", "polytouchin"}:
        out.append(({"id": "pressure", "label": "Pression", "min": 0, "max": 1, "def": 0, "step": 0.01}, 2))
    if "pgmin" in found:
        out.append(({"id": "program", "label": "Programme", "min": 0, "max": 128, "def": 0, "step": 1}, 3))
    for n in sorted(ccs):
        if n == 74:                              # the slide of a voice: its channel's (MPE)
            out.append(({"id": "slide", "label": "CC 74", "min": 0, "max": 1, "def": 0, "step": 0.01}, 174))
        else:
            out.append(({"id": "cc%d" % n, "label": "CC %d" % n, "min": 0, "max": 127, "def": 0, "step": 1, "cc": n}, 100 + n))
    return False, out


# ── the patch, read as text: where its objects are, the abstractions it uses ──

def boxes(path):
    """Every [object] of a .pd file, subpatches included: (its words, x, y), in the file's order."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    out = []
    for rec in re.split(r"(?<!\\);\r?\n", text):
        w = rec.split()
        if len(w) > 4 and w[0] == "#X" and w[1] == "obj":
            words = " ".join(w[4:])
            words = re.sub(r"\s*,\s*f \d+$", "", words)       # a box's width
            out.append((words.split(), w[2], w[3]))
    return out


def abstractions(patch, paths):
    """The .pd files a patch uses, and theirs: {name: path}. Looked for beside the patch, then in `paths`."""
    lib = os.path.join(os.path.dirname(HVCC), "..", "lib", "python*", "site-packages", "hvcc", "interpreters", "pd2hv", "libs", "pd", "*.pd")
    own = {os.path.basename(f)[:-3] for f in glob.glob(lib)}      # an object of Pure Data is never a file beside the patch
    found, todo = {}, [patch]
    while todo:
        for words, _, _ in boxes(todo.pop()):
            name = words[0]
            if name in found or name in own or not re.match(r"^[A-Za-z0-9_~+\-./]+$", name):
                continue
            for d in [os.path.dirname(patch)] + paths:
                p = os.path.join(d, name + ".pd")
                if os.path.isfile(p) and os.path.abspath(p) != os.path.abspath(patch):
                    if "/" in name:
                        raise Refused("l'abstraction [%s] est dans un sous-dossier : la mettre à côté du patch" % name)
                    found[name] = p
                    todo.append(p)
                    break
    return found


def where(files, name):
    """« patch.pd, en x 10, y 40 »: the first box of that name."""
    for f in files:
        for words, x, y in boxes(f):
            if words and words[0] == name:
                return "%s, en x %s, y %s" % (os.path.basename(f), x, y)
    return ""


def said(line, files):
    """An error of hvcc, in French when it is a known one. None: the consequence of another."""
    m = re.search(r"Don't know how to parse object \"([^\"]+)\"", line)
    if m:
        at = where(files, m.group(1))
        return ("[%s]%s : Heavy ne connaît pas cet objet, et aucune abstraction « %s.pd » n'est à côté du patch "
                "(les objets que Heavy accepte : https://wasted-audio.github.io/hvcc/)" % (
                    m.group(1), " (%s)" % at if at else "", m.group(1)))
    if "null object placeholder" in line:
        return None
    at = re.search(r'\[(.+?)\] in "([^"]+)" @ \(x:(-?\d+), y:(-?\d+)\)', line)
    place = "[%s] (%s, en x %s, y %s) : " % at.groups() if at else ""
    if "Top-level graphs may not contain inlet~ or outlet~" in line:
        return "le patch a des [inlet~] ou [outlet~] à son premier niveau : mettre [adc~ 1 2] et [dac~ 1 2]"
    if "Default parameter value is" in line:
        return place + "le défaut est hors des bornes ([r nom @hv_param min max défaut])"
    if "does not support control connections" in line:
        return place + "[adc~] et [dac~] ne reçoivent pas de messages dans Heavy : enlever cette connexion"
    if "message concatenation" in line:
        return place + "Heavy n'accepte un $1 dans un message que seul entre deux espaces : " + line.rsplit(": ", 1)[-1]
    if "does not support multiple expressions" in line:
        return place + "une seule expression par [expr]"
    if "error while connecting two objects" in line:
        return place + "une connexion que Heavy ne sait pas faire (entrée ou sortie absente de sa version de l'objet)"
    return "Heavy dit : " + re.sub(r"^\w+: ", "", line)


def run_hvcc(patch, name, paths, out, files):
    if not os.path.exists(HVCC):
        raise Refused("hvcc n'est pas installé (%s) : HVCC=<python de son environnement>" % HVCC)
    cmd = [HVCC, "-c", RUN_HVCC, patch, "-o", out, "-n", name, "--copyright", "Drawn by hvcc from the patch beside it; "
           "Heavy's runtime: ISC."]
    if paths:
        cmd += ["-p"] + paths
    r = subprocess.run(cmd, capture_output=True, text=True, env={**os.environ, "PYTHONHASHSEED": "0"})
    text = re.sub(r"\x1b\[\d+m", "", r.stdout)
    errors = [m.group(1) for m in re.finditer(r"^\s*\d+\) Error (.+)$|^Error (.+)$", text, re.M) if m.group(1)]
    errors += [m.group(1) for m in re.finditer(r"^Error (.+)$", text, re.M)]
    warnings = [m.group(1) for m in re.finditer(r"^\s*\d+\) Warning (.+)$", text, re.M)]
    if errors or r.returncode:
        if any("Don't know how to parse" in e for e in errors):   # the connections to what it does not know follow from it
            errors = [e for e in errors if "error while connecting" not in e]
        told = [e for e in dict.fromkeys(said(e, files) for e in errors) if e]
        if not told:
            told = ["hvcc s'est arrêté : " + ((r.stderr.strip() or text.strip() or "sans rien dire").splitlines()[-1])]
        raise Refused(*told)
    ir = glob.glob(os.path.join(out, "ir", "*.heavy.ir.json"))
    if not ir:
        raise Refused("hvcc n'a rien écrit pour ce patch : a-t-il un [dac~] relié à quelque chose ?")
    with open(ir[0], encoding="utf-8") as f:
        return json.load(f), [re.sub(r"^\w+: ", "", w) for w in warnings]


# ── the module ──

def class_name(mid):
    return "Heavy" + "".join(w.capitalize() for w in mid.split("-"))


def param_id(name):
    s = re.sub(r"[^a-z0-9_]+", "_", name.strip().lower()).strip("_")
    return s if s and s[0].isalpha() else "p_" + s


def label_of(name):
    s = re.sub(r"[_\-]+", " ", name).strip()
    return s[:1].upper() + s[1:]


HEADER = """#pragma once
/* GENERATED by scripts/modules/import-heavy.py from {patch}: do not edit, import the patch again. */
#include "../Module.h"

struct {cls} {{
  static constexpr int OUTS = {outs};
  static constexpr bool BACKGROUND = {background};   // its delay lines are wiped by idle(), not in the audio task
#ifdef HEAVY_PROBE
  static constexpr uint32_t ARENA = 16u << 20, BYTES = ARENA + (1u << 20);
#elif defined(__EMSCRIPTEN__)
  static constexpr uint32_t ARENA = {arena_web}u, BYTES = {bytes_web}u;   // a browser may run at 96 kHz
#else
  static constexpr uint32_t ARENA = {arena}u, BYTES = {bytes}u;           // measured at 48 kHz
#endif
  static constexpr uint32_t bytes() {{ return BYTES; }}
  static void* create(void* mem, int sampleRate, const Modules::Module& self);
  static void  compute(void* h, int frames, float** in, float** out);
  static void  clear(void* h);
  static void  idle(void* h);
  static void  set(void* h, uint8_t i, float v);
  static void  note(void* h, float freq, float gate, float gain);
  static float read(void* h, uint8_t i);
  // What the importer and the adapter's bench ask it:
  static uint32_t stateBytes();              // with the arena
  static uint32_t arenaUsed(void* h);
  static bool     arenaFailed(void* h);
  static uint32_t dropped(void* h);          // messages the pool had no room for
  static uint32_t messagesUsed(void* h);     // bytes of the pool ever used
  static void     advanceClock(void* h, uint32_t samples);
}};
"""

SOURCE = """/* GENERATED by scripts/modules/import-heavy.py from {patch}: do not edit, import the patch again. */
#include "{cls}.h"
#include "HeavyAdapter.h"
{includes}
#define HEAVY_MODULE   {cls}
#define HEAVY_CLASS    Heavy_{name}
#define HEAVY_ARENA    {cls}::ARENA
#define HEAVY_COPIES   {copies}
#define HEAVY_INS      {ins}
#define HEAVY_OUTS     {outs}
#define HEAVY_POOL_KB  {pool}
#define HEAVY_QUEUE_KB {queue}
#define HEAVY_PARAMS   {params}
#define HEAVY_MIDI     {midi}
#define HEAVY_SLIDE    {slide}
#define HEAVY_NOTEIN   {notein}
#define HEAVY_CTLIN    {ctlin}
#define HEAVY_BENDIN   {bendin}
#define HEAVY_TOUCHIN  {touchin}
#define HEAVY_POLYTOUCHIN {polytouchin}
#define HEAVY_PGMIN    {pgmin}
#define HEAVY_MIDIIN   {midiin}
#define HEAVY_REALTIMEIN {midirealtimein}
#define HEAVY_SENDS    {sends}
#define HEAVY_NOTEOUT  {noteout}
#define HEAVY_CTLOUT   {ctlout}
#define HEAVY_BENDOUT  {bendout}
#define HEAVY_TOUCHOUT {touchout}
#define HEAVY_POLYTOUCHOUT {polytouchout}
#define HEAVY_PGMOUT   {pgmout}
#define HEAVY_MIDIOUT  {midiout}
#define HEAVY_BUS      {bus}
#include "HeavyModule.inc"
"""

PROBE = r"""
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "@HEADER@"
using Ops = @CLS@;
static const Modules::Param P[] = { @PARAMS@ {nullptr, nullptr, nullptr, 0, 0, 0, false} };
static const Modules::Module M = {"probe", "p", P, @NP@, Ops::bytes(), Ops::create, Ops::compute, Ops::clear, Ops::set,
  Modules::@ROLE@, Ops::OUTS, 1, 1, Ops::note, nullptr, 0, Ops::read, Ops::idle};
extern "C" void nidmi_midi_out(int, int, int) {}
/* A patch that hears the messages themselves: as many as enter it in one block, of every kind. */
static void crowd(void* h, int p, int from, int n) {
  static const int KIND[] = {0x90, 0xB0, 0xE0, 0xA0, 0xD0, 0xC0, 0x80, 0xF8};
  for (int i = 0; i < n; i++) {
    const int k = KIND[(from + i) & 7];
    Ops::set(h, p, Modules::midiPacked(k == 0xF8 ? k : k | ((i >> 3) & 15), (from * 7 + i) & 127, (i * 31 + 1) & 127));
  }
}
static void run(void* h, int blocks) {
  static float a[128], b[128], c[128], d[128];
  static unsigned r = 1;
  float* in[2] = {a, b}; float* out[2] = {c, d};
  for (int k = 0; k < blocks; k++) {
    for (int i = 0; i < 128; i++) { r = r * 1664525u + 1013904223u; a[i] = b[i] = ((r >> 8) / 8388608.0f - 1.0f) * 0.5f; }
    Ops::compute(h, 128, in, out);
    Ops::idle(h);
  }
}
int main() {
  const int rates[] = {44100, 48000, 96000};
  uint32_t used[3];
  long dropped = 0; uint32_t messages = 0;
  for (int k = 0; k < 3; k++) {
    void* mem = std::calloc(1, Ops::bytes());   // zeros: the least it needs. The benches create it on what a card gives
    void* h = Ops::create(mem, rates[k], M);
    if (!h || Ops::arenaFailed(h)) { std::printf("{\"ok\":false}\n"); return 0; }
    used[k] = Ops::arenaUsed(h);
    if (k == 1) {
      for (int p = 0; p < M.paramCount; p++) {
        for (int s = 0; s < 40; s++) { Ops::set(h, p, s & 1 ? P[p].hi : P[p].lo); run(h, 4); }
        Ops::set(h, p, P[p].def);
      }
      for (int p = 0; p < M.paramCount; p++)
        if (!std::strcmp(P[p].id, Modules::MIDI_PARAM)) {
          for (int s = 0; s < 60; s++) { crowd(h, p, s, 16); run(h, 1); }
          run(h, 100);
          for (int s = 0; s < 40; s++) {
            Ops::set(h, p, Modules::midiPacked(0x90, 30 + 2 * s, 100)); run(h, 6);
            Ops::set(h, p, Modules::midiPacked(0x80, 30 + 2 * s, 0)); run(h, 3);
          }
        }
      for (int s = 0; s < 40; s++) { Ops::note(h, 110.0f + 20 * s, 1, 0.8f); run(h, 6); Ops::note(h, 110.0f + 20 * s, 0, 0.8f); run(h, 3); }
      for (int s = 0; s < 3; s++) for (int p = 0; p < M.paramCount; p++) { Ops::set(h, p, s & 1 ? P[p].lo : P[p].hi); run(h, 1); }
      run(h, 400);
      dropped = Ops::dropped(h); messages = Ops::messagesUsed(h);
    }
    std::free(mem);
  }
  std::printf("{\"ok\":true,\"at44\":%u,\"at48\":%u,\"at96\":%u,\"dropped\":%ld,\"messages\":%u,\"state\":%u}\n", used[0], used[1], used[2], dropped, messages, Ops::stateBytes() - Ops::ARENA);
}
"""


def cfloat(v):
    return repr(float(v)) + "f"


def probe(folder, cls, m, tmp):
    """The patch compiled and played on this computer: what it takes of memory, and its messages."""
    params = "".join("{%s, %s, nullptr, %s, %s, %s, false}, " % (
        json.dumps(p["id"]), json.dumps(p["id"]), cfloat(p["def"]), cfloat(p["min"]), cfloat(p["max"])) for p in m["params"])
    src = (PROBE.replace("@HEADER@", os.path.join(folder, cls + ".h")).replace("@CLS@", cls).replace("@PARAMS@", params)
           .replace("@NP@", str(len(m["params"]))).replace("@ROLE@", "INST_ROLE" if m["role"] == "inst" else "FX_ROLE"))
    cpp, exe = os.path.join(tmp, "probe.cpp"), os.path.join(tmp, "probe")
    with open(cpp, "w", encoding="utf-8") as f:
        f.write(src)
    r = subprocess.run(["c++", "-std=c++17", "-O1", "-DHEAVY_PROBE", "-I", ml.MODULES_DIR, "-I", os.path.join(ml.MODULES_DIR, "low-pass"),
                        "-o", exe, cpp, os.path.join(folder, cls + ".cpp")], capture_output=True, text=True)
    if r.returncode:
        raise Refused("le code tiré du patch ne se compile pas : " + next((x for x in r.stderr.splitlines() if "error:" in x), "?"))
    r = subprocess.run([exe], capture_output=True, text=True, timeout=120)
    if r.returncode or not r.stdout.strip():
        raise Refused("le patch s'arrête quand on le joue (code %d)" % r.returncode)
    j = json.loads(r.stdout.strip().splitlines()[-1])
    if not j["ok"]:
        raise Refused("le patch demande plus de 16 Mo de mémoire")
    return j


def main():
    a = argparse.ArgumentParser()
    a.add_argument("patch")
    a.add_argument("id")
    for k in ("prefix", "label", "family", "license", "author", "origin"):
        a.add_argument("--" + k)
    a.add_argument("--voices", type=int, help="an instrument: the voices a block gets by default")
    a.add_argument("--paths", nargs="+", default=[], help="folders where the patch's abstractions are looked for")
    a.add_argument("--pool", type=int, help="KB for the messages waiting in the patch (default 4)")
    a.add_argument("--dir", help="the folder of modules to write into (default: the firmware's, src/audio/modules)")
    o = a.parse_args()
    mid = o.id
    res = {"ok": False, "id": mid, "errors": [], "warnings": []}
    work = tempfile.mkdtemp(prefix="nidmi-heavy-")
    try:
        make(o, mid, res, work)
        res["ok"] = not res["errors"]
    except Refused as e:
        res["errors"] += list(e.args)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for w in res["warnings"]:
        print("  ! " + w)
    for e in res["errors"]:
        print("  ✗ " + e)
    print(json.dumps(res, ensure_ascii=False))
    return 0 if res["ok"] else 1


def make(o, mid, res, work):
    if not ml.ID_RE.match(mid):
        raise Refused("id « %s » : des minuscules, des chiffres et des tirets" % mid)
    if not os.path.isfile(o.patch):
        raise Refused("fichier introuvable : %s" % o.patch)
    patch = os.path.abspath(o.patch)
    with open(patch, "rb") as f:
        if not f.read(16).startswith(b"#N canvas"):
            raise Refused("%s n'est pas un patch Pure Data (il ne commence pas par « #N canvas »)" % os.path.basename(patch))
    root = os.path.abspath(o.dir) if o.dir else ml.MODULES_DIR
    folder = os.path.join(root, mid)
    old = {}
    if os.path.isdir(folder):
        mj = os.path.join(folder, "module.json")
        if os.path.isfile(mj):
            with open(mj, encoding="utf-8") as f:
                old = json.load(f)
        if os.listdir(folder) and "heavy" not in old:
            raise Refused("« %s » existe déjà et ne vient pas d'un patch Pure Data : choisir un autre id" % mid)

    # Built apart, and put in place only when all went well: a refused patch leaves the module as it was.
    paths = [os.path.abspath(p) for p in o.paths]
    abst = abstractions(patch, paths)
    res["files"] = [patch] + sorted(abst.values())     # what a watcher follows
    new = os.path.join(work, "modules", mid)
    os.makedirs(new)
    os.symlink(os.path.join(ml.MODULES_DIR, "Module.h"), os.path.join(work, "modules", "Module.h"))
    os.symlink(os.path.join(ml.MODULES_DIR, "Modules.gen.h"), os.path.join(work, "modules", "Modules.gen.h"))
    name = os.path.basename(patch)
    shutil.copyfile(patch, os.path.join(new, name))
    for n, p in abst.items():
        shutil.copyfile(p, os.path.join(new, n + ".pd"))
    files = [os.path.join(new, name)] + [os.path.join(new, n + ".pd") for n in abst]
    hv = re.sub(r"[^a-z0-9]", "_", mid)
    if hv[0].isdigit():
        hv = "m_" + hv
    ir, warnings = run_hvcc(files[0], hv, [new], os.path.join(work, "out"), files)
    res["warnings"] += ["Heavy prévient : " + w for w in warnings]

    # Its inputs, its outputs, its role.
    ins, outs = ir["signal"]["numInputBuffers"], ir["signal"]["numOutputBuffers"]
    receivers = ir["control"]["receivers"]
    settings = {r["display"]: r for r in receivers.values() if r.get("extern") == "param"}
    heard = {o: receivers.get(r, {}).get("hash") or "0" for o, r in MIDI_IN.items()}
    role = "inst" if ins == 0 and (heard["notein"] != "0" or heard["midiin"] != "0") else "fx"
    if role == "fx" and ins == 0 and {"freq", "gate"} <= set(settings):
        raise Refused("[r freq @hv_param] et [r gate @hv_param] : la note arrive par [notein], les @hv_param sont les réglages du rack")
    if not outs:
        raise Refused("le patch ne sort rien : un [dac~] relié")
    if ins > 2 or outs > 2:
        raise Refused("le patch a %d entrées et %d sorties : deux au plus, [adc~ 1 2] et [dac~ 1 2]" % (ins, outs))
    if role == "fx" and ins == 0:
        res["warnings"].append("sans [adc~] ni [notein] : un effet "
                               "qui sonne seul (un générateur)")
    for r in receivers.values():
        if r.get("extern") == "event":
            res["warnings"].append("[r %s @hv_event] n'est relié à rien sur la carte : un réglage s'écrit @hv_param" % r["display"])

    # Its settings, in the order of the patch — or, imported again, the module's own: it is the cue's.
    order = [w[1] for f in files for w, _, _ in boxes(f) if len(w) > 1 and w[0] in ("r", "receive")]
    names = sorted(settings, key=lambda n: order.index(n) if n in order else len(order))
    one, midi = midi_of(files, role)
    taken = {p["id"] for p, _ in midi} | (set(ml.VOICE_ZONES) if role == "inst" else set()) | {"volume"}
    kept = {p.get("zone") or p["id"]: p for p in old.get("params", []) if not p.get("midi")}
    before = list(kept)
    names.sort(key=lambda n: before.index(n) if n in before else len(before))
    params = []
    for n in names:
        at, was = settings[n]["attributes"], kept.get(n, {})
        kind = at.get("type", "float")
        pid = param_id(n)
        p = {"id": was.get("id") or ("p_" + pid if pid in taken else pid), "zone": n, "label": was.get("label") or label_of(n),
             "min": at["min"], "max": at["max"], "def": at["default"],
             "step": was.get("step") or (1 if kind in ("bool", "int") else 0.01 if at["max"] - at["min"] <= 100 else 1)}
        for k in ("unit", "scale", "options"):
            if k in was:
                p[k] = was[k]
        if kind == "bool" and "options" not in p and (p["min"], p["max"]) == (0, 1):
            p["options"] = ["Non", "Oui"]
        params.append(p)
    if not params and not midi:              # the contract asks for one parameter: one that nobody sees nor hears
        midi = [({"id": "none", "label": "-", "min": 0, "max": 1, "def": 0, "step": 1}, 9)]
    params += [{**p, "midi": True} for p, _ in midi]

    # What it says to the scripts: [s name @hv_param min max].
    sends, sent = {}, {}
    for x in ir["objects"].values():
        if x["type"] == "__send" and x["args"]["name"] in MIDI_OUT.values():
            sent[x["args"]["name"]] = x["args"]["hash"] + "u"
        elif x["type"] == "__send" and x["args"].get("extern") == "param" and not x["args"]["name"].startswith("__hv_"):
            sends[x["args"]["name"]] = x["args"]
    kept_bus = {b.get("zone") or b["id"]: b for b in old.get("bus", [])}
    bus = []
    for n, x in sorted(sends.items()):
        b = {"id": kept_bus.get(n, {}).get("id") or param_id(n).replace("_", "-"), "zone": n,
             "min": x["attributes"].get("min", 0), "max": x["attributes"].get("max", 1)}
        if kept_bus.get(n, {}).get("label"):
            b["label"] = kept_bus[n]["label"]
        bus.append(b)

    if bus:
        res["warnings"].append("[s %s @hv_param] : dit aux scripts par la carte ; le navigateur, lui, ne le dit pas encore" % bus[0]["zone"])

    cls = old.get("class") or class_name(mid)
    pool = o.pool or old.get("heavy", {}).get("pool") or (8 if one else 4)
    prov = old.get("provenance") or {"tool": "heavy", "origin": o.origin or "own", "license": o.license or "proprietary",
                                     "author": o.author or "NiDMI"}
    if old.get("provenance"):
        for k in ("license", "author", "origin"):
            if getattr(o, k):
                prov[k] = getattr(o, k)
    prov["compiler"] = "hvcc " + hvcc_version()
    prov["runtime"] = "Heavy (Enzien Audio, Wasted Audio), ISC"
    m = {"id": mid, "label": o.label or old.get("label") or label_of(mid), "role": role,
         "family": o.family or old.get("family") or "other", "external": True, "kind": "cpp", "class": cls,
         "header": cls + ".h", "sources": [cls + ".cpp"], "heavy": {"patch": name, "pool": pool},
         "prefix": o.prefix or old.get("prefix") or re.sub(r"[^a-z0-9]", "", mid)[:4],
         "inputs": 0 if role == "inst" else 2, "outputs": outs if role == "inst" else 2, "params": params}
    if role == "inst":
        v = {"def": 1, "max": 1} if one else old.get("voices")
        if not v or not one and v["max"] == 1:   # none yet, or it was one instance until now
            v = {"def": 4, "max": ml.VOICES_MAX}
        if o.voices:
            v["def"] = max(1, min(o.voices, v["max"]))
        m["voices"] = v
    if role == "fx" and ins == 0:
        m["generator"] = True
    if bus:
        m["bus"] = bus
    for k in ("ui", "picture", "upstream"):
        if k in old:
            m[k] = old[k]
    m["provenance"] = prov

    # Heavy's code: what hvcc wrote, less the three files the adapter replaces.
    code = os.path.join(work, "out", "c")
    if any("nam" in f.lower() for f in os.listdir(code)):
        raise Refused("un objet NAM (réseau de neurones) : sa source n'a pas de licence écrite, on ne le prend pas")
    os.makedirs(os.path.join(new, "heavy"))
    sources = []
    for f in sorted(os.listdir(code)):
        if f in REPLACED or not os.path.isfile(os.path.join(code, f)):
            continue
        shutil.copyfile(os.path.join(code, f), os.path.join(new, "heavy", f))
        if f.endswith((".c", ".cpp")):
            sources.append(f)
    for f in ("HeavyAdapter.h", "HeavyModule.inc"):
        shutil.copyfile(os.path.join(ADAPTER, f), os.path.join(new, f))
    copies = 2 if role == "fx" and ins == 1 and outs == 1 else 1
    queue = 8 if one else 2 if len(params) <= 16 else 4
    said = {o: sent.get(r, "0") for o, r in MIDI_OUT.items()}

    def write(arena=0, bytes_=0, arena_web=0, bytes_web=0, background=True):
        with open(os.path.join(new, cls + ".h"), "w", encoding="utf-8") as f:
            f.write(HEADER.format(patch=name, cls=cls, outs=outs if role == "inst" else 2, arena=arena, bytes=bytes_,
                                  arena_web=arena_web, bytes_web=bytes_web, background="true" if background else "false"))
        with open(os.path.join(new, cls + ".cpp"), "w", encoding="utf-8") as f:
            f.write(SOURCE.format(patch=name, cls=cls, name=hv, copies=copies, ins=ins, outs=outs, pool=pool, queue=queue,
                                  includes="\n".join('#include "heavy/%s"' % s for s in sources),
                                  params=" ".join([settings[n]["hash"] + "u," for n in names] + ["0u,"] * len(midi)),
                                  midi=" ".join(["0,"] * len(names) + ["%d," % c for _, c in midi]), slide=int(role == "inst"), **heard,
                                  **said, sends=int(any(h != "0" for h in said.values())),
                                  bus=", ".join(sends[b["zone"]]["hash"] + "u" for b in bus) or "0u"))

    write()
    j = probe(new, cls, m, work)
    size = (j["state"] + 15) // 8 * 8      # besides the arena, on this computer: 64 bits, more than on the card
    arena, web = j["at48"] + 64, j["at96"] + 64
    bytes_, bytes_web = arena + size, web + size
    # Its delay lines: what grows with the sample rate (48 -> 96 kHz) is what a clear() has to wipe.
    background = (j["at96"] - j["at48"]) > WIPE_IN_CLEAR
    write(arena, bytes_, web, bytes_web, background)
    if background:
        m["background"] = True
    if bytes_web > WEB_ROOM:
        m["web_memory"] = (bytes_web + 65535) // 65536 * 65536
    res["bytes"] = bytes_
    if bytes_ > MEMORY_MAX:
        res["errors"].append("le patch demande %.1f Mo : 1 Mo au plus par module (raccourcir ses [delwrite~] et ses tables)" % (
            bytes_ / 1048576.0))
    if j["dropped"]:
        res["errors"].append("le patch envoie plus de messages qu'il n'a de place : %d perdus à l'essai — --pool %d" % (j["dropped"], pool * 2))
    res["errors"] += ml.check(m, new)
    with open(os.path.join(new, "module.json"), "w", encoding="utf-8") as f:
        json.dump(m, f, ensure_ascii=False, indent=2)
        f.write("\n")
    if res["errors"]:
        return
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    os.makedirs(root, exist_ok=True)
    if root != ml.MODULES_DIR:      # a user's folder: what its modules reach by "../"
        for h in ("Module.h", "Modules.gen.h"):
            link = os.path.join(root, h)
            if os.path.islink(link):
                os.remove(link)
            os.symlink(os.path.join(ml.MODULES_DIR, h), link)
    shutil.copytree(new, folder)
    res["params"] = len(names)
    print("  %s : %s, %d réglage(s), %d Ko de mémoire" % (folder, "un instrument" if role == "inst" else "un effet", len(names),
                                                          (bytes_ + 1023) // 1024))


def hvcc_version():
    r = subprocess.run([HVCC, "-c", "from importlib.metadata import version; print(version('hvcc'))"], capture_output=True, text=True)
    return r.stdout.strip() or "?"


if __name__ == "__main__":
    sys.exit(main())
