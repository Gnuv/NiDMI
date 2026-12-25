#!/usr/bin/env python3
"""LE BANC DE CONFORMITÉ D'UN MODULE (MESURES §284) : ce qui rend FIABLE un module porté —
par une IA ou par quiconque. Vert, il peut entrer dans une recette ; rouge, il dit pourquoi.

    python3 scripts/modules/check-module.py <id> [--carte 192.168.7.1] [--data <fichier>]

  1. son module.json (modulelib.check : ids, bornes, licence permissive ou propre, picture) ;
  2. compilé SUR L'ORDINATEUR avec son adaptateur (FaustModule<T> ou sa classe), avec -Wall ;
  3. exécuté : create dans un tampon de `bytes` octets, puis
     - compute sans allocation (operator new compté autour) ;
     - chaque paramètre balayé de sa borne basse à sa borne haute (par octaves s'il en a), et
       des sauts brusques min <-> max d'un bloc à l'autre, sur du bruit et des impulsions :
       ni NaN, ni infini, ni sortie au-delà de +36 dB (la leçon du biquad à 20 Hz, §229) ;
     - le silence en entrée, après le bruit : la sortie revient finie, sans valeurs
       dénormales (le coût caché d'une queue qui décroît, sur la carte) ;
     - clear() : après lui, du silence donne du silence ;
  3 bis. ce que le C++ du module garde HORS de son état : un tableau statique (une table de sinus
     d'os.osc : 256 Ko) va dans la RAM interne de la carte, qui n'en a que quelques dizaines de Ko
     libres — refusé au-delà de 1 Ko ; et create() ne doit rien prendre au tas (la PSRAM donnée suffit) ;
  3 ter. sa version pour le NAVIGATEUR (MESURES §388) : engines/card-modules/<id>.wasm du dépôt de
     l'app (NIDMI_APP, sinon ~/Documents/OSC CRReaM/nidmi), construite par scripts/modules/build-web.py
     depuis CETTE source — l'empreinte gravée dans <id>.json doit être celle du module tel qu'il est.
     Sans elle, une carte simulée et le relais sans carte se taisent sur ce module, sans le dire.
     --skip-web l'écarte (le geste unique, faust.py, avant de construire le wasm ; dit en avertissement),
     --web-only ne fait qu'elle (faust.py, après) ;
  3 quater. un module qui LIT un fichier (`data` du module.json, MESURES §448 : le modèle d'un Mold) le
     demande à la carte (nidmi_inst_data) : --data <fichier> le lui donne ici. Sans lui, il reste muet — dit
     en avertissement, pas en erreur ;
  4. avec --carte : ce que la CARTE a mesuré de ce module (GET /api/audio/costs), s'il a déjà
     joué — le coût réel, cycles par échantillon, et la part du cœur 1.

La dernière ligne est du JSON ({"ok":…, "id":…, "errors":[…], "warnings":[…], …}) pour le
serveur de construction. Le compilateur : c++ de l'ordinateur (clang sur un Mac)."""
import argparse
import math
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.request

sys.dont_write_bytecode = True   # no __pycache__ in the repositories
sys.path.insert(0, os.path.dirname(__file__))
import modulelib as ml  # noqa: E402

HARNESS = r'''
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <initializer_list>   // the harness iterates over {outL, outR}: a module may include nothing that brings it (talk, MESURES §410)
#include "Module.h"
#include "FaustModule.h"
#include "@ID@/@HEADER@"

static long g_news = 0;
void* operator new(std::size_t n) { g_news++; void* p = std::malloc(n ? n : 1); if (!p) throw std::bad_alloc(); return p; }
void* operator new[](std::size_t n) { g_news++; void* p = std::malloc(n ? n : 1); if (!p) throw std::bad_alloc(); return p; }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace Modules {
const Param P[] = { @PARAMS@ };
const BusOut B[] = { @BUSLIST@ };
using Ops = @OPS@;
const Module M = {"@ID@", "@PREFIX@", P, @NP@, Ops::bytes(), Ops::create, Ops::compute, Ops::clear, Ops::set,
                  @ROLE@, @OUTS@, 1, 8, @NOTE@, @BUS@, @NBUS@, @READ@, @IDLE@};
}
using namespace Modules;

/* What a module that declares `data` reads (MESURES §448, §453): the card gives it (Imports.cpp), here the file of
 * --data (NIDMI_CHECK_DATA), read once outside compute's count; none: null, the module stays silent. */
extern "C" const void* nidmi_inst_data(uint32_t* bytes) {
  static void* d = nullptr;
  static uint32_t n = 0;
  static bool read = false;
  if (!read) {
    read = true;
    const long news = g_news;
    if (const char* path = std::getenv("NIDMI_CHECK_DATA"))
      if (FILE* f = std::fopen(path, "rb")) {
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (size > 0 && (d = std::malloc((size_t)size)) && std::fread(d, 1, (size_t)size, f) == (size_t)size) n = (uint32_t)size;
        else { std::free(d); d = nullptr; }
        std::fclose(f);
      }
    g_news = news;
  }
  if (bytes) *bytes = n;
  return d;
}

/* What a module sends as MIDI (Module.h): counted. */
static long g_sent = 0;
extern "C" void nidmi_midi_out(int, int, int) { g_sent++; }

static const int N = 128, SR = 48000;
static float inL[N], inR[N], outL[N], outR[N];
static unsigned rng = 22222;
static float noise() { rng = rng * 1664525u + 1013904223u; return ((rng >> 8) / 8388608.0f - 1.0f) * 0.5f; }

struct Stat { long nan = 0, inf = 0, loud = 0, denorm = 0, news = 0; float peak = 0; };
static const bool IS_INST = @ISINST@;
static void run(void* h, int blocks, int kind, Stat& s) {    // kind 0 noise, 1 impulses, 2 silence
  for (int b = 0; b < blocks; b++) {
    if (IS_INST) kind = 2;                // a voice has no input: what it plays is the note
    for (int i = 0; i < N; i++) {
      float x = kind == 0 ? noise() : (kind == 1 ? ((b * N + i) % 4800 == 0 ? 1.0f : 0.0f) : 0.0f);
      inL[i] = x; inR[i] = kind == 0 ? noise() : x;
    }
    float* in[2] = {inL, inR};
    float* out[2] = {outL, outR};
    long before = g_news;
    M.compute(h, N, in, out);
    if (M.idle) M.idle(h);                               // its background work (§387), here in turn
    s.news += g_news - before;
    for (uint8_t k = 0; k < M.busCount; k++) {         // what it says to the scripts (§380): never a NaN
      float v = M.read(h, k);
      if (std::isnan(v)) s.nan++; else if (std::isinf(v)) s.inf++;
    }
    for (int i = 0; i < N; i++)
      for (float y : {outL[i], outR[i]}) {
        if (std::isnan(y)) s.nan++;
        else if (std::isinf(y)) s.inf++;
        else {
          float a = std::fabs(y);
          if (a > 64.0f) s.loud++;
          if (a > s.peak) s.peak = a;
          if (a != 0.0f && a < 1.17549435e-38f) s.denorm++;
        }
      }
  }
}
static float at(const Param& p, float f) {
  return p.octaves && p.lo > 0 ? p.lo * std::pow(p.hi / p.lo, f) : p.lo + (p.hi - p.lo) * f;
}

/* AN INSTRUMENT'S VOICE (§378): notes across the keyboard and the velocities, held then released,
 * every parameter swept and jumped WHILE a note sounds; after the release, does it fall silent? */
static float hz(int note) { return 440.0f * std::pow(2.0f, (note - 69) / 12.0f); }
/* A module that hears the messages themselves (Module.h, MIDI_PARAM) is given its notes so. */
static void play(void* h, float freq, float gate, float gain) {
  for (int k = 0; k < M.paramCount; k++)
    if (!std::strcmp(M.params[k].id, MIDI_PARAM)) {
      const int n = (int)(69.5f + 12.0f * std::log2(freq / 440.0f));
      M.set(h, k, midiPacked(gate > 0 ? 0x90 : 0x80, (uint8_t)n, gate > 0 ? (uint8_t)(gain * 127.0f) : 0));
      return;
    }
  M.note(h, freq, gate, gain);
}
static int voice(void* h) {
  Stat sweep, jumps, tail, cleared, silence;
  const int notes[] = {0, 36, 60, 69, 96, 127};
  for (int k = 0; k < (M.paramCount ? M.paramCount : 1); k++) {
    for (int step = 0; step <= 8; step++) {
      for (int j = 0; j < M.paramCount; j++) M.set(h, j, M.params[j].def);
      if (M.paramCount) M.set(h, k, at(M.params[k], step / 8.0f));
      const int n = notes[step % 6];
      play(h, hz(n), 1.0f, step % 2 ? 1.0f : 0.3f);
      run(h, 40, 2, sweep);
      play(h, hz(n), 0.0f, 0.0f);
      run(h, 40, 2, sweep);
    }
    play(h, hz(60), 1.0f, 1.0f);
    for (int b = 0; b < 200 && M.paramCount; b++) { M.set(h, k, (b & 1) ? M.params[k].hi : M.params[k].lo); run(h, 1, 2, jumps); }
    play(h, hz(60), 0.0f, 0.0f);
    if (M.paramCount) M.set(h, k, M.params[k].def);
  }
  for (int j = 0; j < M.paramCount; j++) M.set(h, j, M.params[j].def);
  for (int r = 0; r < 20; r++) {        // fast notes: retriggers, the last one held
    play(h, hz(48 + r), 1.0f, 1.0f); run(h, 2, 2, tail);
    play(h, hz(48 + r), 0.0f, 0.0f); run(h, 1, 2, tail);
  }
  play(h, hz(60), 1.0f, 1.0f);
  run(h, 400, 2, tail);
  play(h, hz(60), 0.0f, 0.0f);
  run(h, 3750, 2, silence);            // 10 s after the release: finite, normal — and silent?
  Stat last;
  run(h, 40, 2, last);
  M.clear(h);
  run(h, 40, 2, cleared);
  std::printf("{\"create\":true,\"bytes\":%u,\"create_news\":%ld,\"inst\":true,"
              "\"sweep\":{\"nan\":%ld,\"inf\":%ld,\"loud\":%ld,\"news\":%ld,\"peak\":%g},"
              "\"jumps\":{\"nan\":%ld,\"inf\":%ld,\"loud\":%ld,\"news\":%ld,\"peak\":%g},"
              "\"tail\":{\"peak\":%g,\"nan\":%ld},"
              "\"silence\":{\"nan\":%ld,\"inf\":%ld,\"denorm\":%ld,\"peak\":%g},\"released\":{\"peak\":%g},"
              "\"cleared\":{\"peak\":%g}}\n",
              (unsigned)M.bytes, 0L,
              sweep.nan, sweep.inf, sweep.loud, sweep.news, sweep.peak,
              jumps.nan, jumps.inf, jumps.loud, jumps.news, jumps.peak, tail.peak, tail.nan,
              silence.nan, silence.inf, silence.denorm, silence.peak, last.peak, cleared.peak);
  return 0;
}

int main() {
  void* mem = std::malloc(M.bytes);
  std::memset(mem, 0xA5, M.bytes);          // a card's PSRAM is not zeros: a module may not count on it
  long before = g_news;
  void* h = M.create(mem, SR, M);
  long createNews = g_news - before;
  if (!h) { std::printf("{\"create\":false}\n"); return 0; }
  if (IS_INST) {
    if (createNews) { std::printf("{\"create\":true,\"bytes\":%u,\"create_news\":%ld}\n", (unsigned)M.bytes, createNews); return 0; }
    return voice(h);
  }
  Stat sweep, jumps, tail, cleared;
  for (int k = 0; k < M.paramCount; k++) {
    for (int step = 0; step <= 8; step++) {
      for (int j = 0; j < M.paramCount; j++) M.set(h, j, M.params[j].def);
      M.set(h, k, at(M.params[k], step / 8.0f));
      run(h, 40, 0, sweep);
      run(h, 40, 1, sweep);
    }
    for (int b = 0; b < 200; b++) { M.set(h, k, (b & 1) ? M.params[k].hi : M.params[k].lo); run(h, 1, b % 3 == 2 ? 1 : 0, jumps); }
    M.set(h, k, M.params[k].def);
  }
  for (int j = 0; j < M.paramCount; j++) M.set(h, j, M.params[j].def);
  run(h, 400, 0, tail);
  Stat silence;
  run(h, 3750, 2, silence);           // 10 s of silence: the tail must stay finite and normal
  M.clear(h);
  run(h, 40, 2, cleared);
  std::printf("{\"create\":true,\"bytes\":%u,\"create_news\":%ld,"
              "\"sweep\":{\"nan\":%ld,\"inf\":%ld,\"loud\":%ld,\"news\":%ld,\"peak\":%g},"
              "\"jumps\":{\"nan\":%ld,\"inf\":%ld,\"loud\":%ld,\"news\":%ld,\"peak\":%g},"
              "\"silence\":{\"nan\":%ld,\"inf\":%ld,\"denorm\":%ld,\"peak\":%g},"
              "\"cleared\":{\"peak\":%g}}\n",
              (unsigned)M.bytes, createNews,
              sweep.nan, sweep.inf, sweep.loud, sweep.news, sweep.peak,
              jumps.nan, jumps.inf, jumps.loud, jumps.news, jumps.peak,
              silence.nan, silence.inf, silence.denorm, silence.peak, cleared.peak);
  return 0;
}
'''


STATIC_MAX = 1024
SIZES = {"float": 4, "int": 4, "double": 8, "char": 1, "short": 2, "int32_t": 4, "uint32_t": 4,
         "int16_t": 2, "uint16_t": 2, "int8_t": 1, "uint8_t": 1, "long": 8}
STATIC_RE = re.compile(r"^\s*static\s+(?!const\b|constexpr\b)(\w+)\s+(\w+)((?:\[\d+\])+)\s*(?:=|;)", re.M)
# A CONST table (static const, constexpr) stays in the flash, read through the cache: no RAM taken (talk's word
# bank, MESURES §410). Only a writable static table costs the card's internal RAM.


def static_tables(header):
    """The static arrays of a module's C++ — (name, bytes), largest first."""
    try:
        with open(header, encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return []
    out = []
    for t, name, dims in STATIC_RE.findall(text):
        n = 1
        for d in re.findall(r"\d+", dims):
            n *= int(d)
        out.append((name, n * SIZES.get(t, 4)))
    return sorted(out, key=lambda x: -x[1])


APP = os.environ.get("NIDMI_APP", os.path.expanduser("~/Documents/OSC CRReaM/nidmi"))


def web_build(mid):
    """Its build for the browser (MESURES 388): the errors, empty when it is there and up to date."""
    out = os.path.join(APP, "engines", "card-modules")
    rebuild = "relancer : python3 scripts/modules/build-web.py %s (dépôt de l'app), puis commiter engines/card-modules/" % mid
    if not os.path.isdir(out):
        return ["le dépôt de l'app est introuvable (%s) : NIDMI_APP=<dépôt de l'app>" % APP]
    if not os.path.isfile(os.path.join(out, mid + ".wasm")):
        return ["pas de version pour le navigateur (engines/card-modules/%s.wasm) : une carte simulée ne le jouerait pas — %s" % (mid, rebuild)]
    try:
        with open(os.path.join(out, mid + ".json"), encoding="utf-8") as f:
            built = json.load(f).get("source")
    except (OSError, ValueError) as e:
        return ["engines/card-modules/%s.json illisible (%s) — %s" % (mid, e, rebuild)]
    if not built:
        return ["la version pour le navigateur ne dit pas de quelle source elle vient — %s" % rebuild]
    if built != ml.source_fingerprint(mid):
        return ["la version pour le navigateur a été construite depuis une autre source que celle du module — %s" % rebuild]
    try:
        with open(os.path.join(out, "modules.json"), encoding="utf-8") as f:
            decl = json.load(f)
        if mid not in [x.get("id") for x in (decl.get("fx") or []) + (decl.get("inst") or [])]:
            return ["engines/card-modules/modules.json ne le déclare pas (le relais sans carte ne l'offrirait pas) — %s" % rebuild]
    except (OSError, ValueError) as e:
        return ["engines/card-modules/modules.json illisible (%s) — %s" % (e, rebuild)]
    return []


DATA = None   # --data: the file a module that declares `data` reads (§453)


def cfloat(v):
    return repr(float(v)) + "f"


def main():
    a = argparse.ArgumentParser()
    a.add_argument("id")
    a.add_argument("--carte")
    a.add_argument("--skip-web", action="store_true")
    a.add_argument("--web-only", action="store_true")
    a.add_argument("--dir", help="the folder of modules it stands in, when it is not the firmware's (a user's patch): its browser build is in its image, not looked for")
    a.add_argument("--data", help="le fichier que lit un module qui déclare `data` (le modèle d'un Mold)")
    o = a.parse_args()
    global DATA
    DATA = os.path.abspath(o.data) if o.data else None
    if DATA and not os.path.isfile(DATA):
        raise SystemExit("--data : %s introuvable" % DATA)
    mid = o.id
    res = {"ok": False, "id": mid, "errors": [], "warnings": []}
    root = os.path.abspath(o.dir) if o.dir else ml.MODULES_DIR
    o.skip_web = o.skip_web or bool(o.dir)
    folder = os.path.join(root, mid)
    if not os.path.isfile(os.path.join(folder, "module.json")):
        res["errors"].append("pas de module « %s » (src/audio/modules/%s/module.json)" % (mid, mid))
        print(json.dumps(res, ensure_ascii=False))
        return 1
    with open(os.path.join(folder, "module.json"), encoding="utf-8") as f:
        m = json.load(f)
    res["errors"] += ml.check(m, folder)
    if res["errors"]:
        for e in res["errors"]:
            print("  ✗ " + e)
        print(json.dumps(res, ensure_ascii=False))
        return 1
    print("  ✓ module.json")
    if o.skip_web:
        res["warnings"].append("version pour le navigateur non vérifiée (--skip-web)")
    else:
        web = web_build(mid)
        res["errors"] += web
        if not web:
            print("  ✓ version pour le navigateur à jour (engines/card-modules/%s.wasm)" % mid)
    if o.web_only:
        for e in res["errors"]:
            print("  ✗ " + e)
        res["ok"] = not res["errors"]
        print(("  VERT : " if res["ok"] else "  ROUGE : ") + mid + " (version pour le navigateur)")
        print(json.dumps(res, ensure_ascii=False))
        return 0 if res["ok"] else 1

    statics = static_tables(os.path.join(folder, m["header"]))
    res["static_bytes"] = sum(b for _, b in statics)
    if res["static_bytes"] > STATIC_MAX:
        res["errors"].append("%d octets de tableaux statiques (%s) : hors de l'état, dans la RAM interne de la carte — "
                             "en Faust, os.oscs ou os.osci au lieu d'os.osc (sa table de sinus fait 256 Ko)" % (
                                 res["static_bytes"], ", ".join("%s %d o" % x for x in statics[:4])))
    params = ", ".join("{%s, %s, %s, %s, %s, %s, %s}" % (
        json.dumps(p["id"]), json.dumps(ml.card_name(m, p)), json.dumps(p["zone"]) if p.get("zone") else "nullptr",
        cfloat(p["def"]), cfloat(p["min"]), cfloat(p["max"]), "true" if p.get("scale") == "log" else "false")
        for p in m["params"])
    ops = ("FaustModule<%s>" % m["class"]) if m["kind"] == "faust" else m["class"]
    inst = m.get("role") == "inst"
    bus = m.get("bus") or []
    src = (HARNESS.replace("@ID@", mid).replace("@HEADER@", m["header"]).replace("@PARAMS@", params)
           .replace("@OPS@", ops).replace("@PREFIX@", m["prefix"]).replace("@NP@", str(len(m["params"])))
           .replace("@ROLE@", "INST_ROLE" if inst else "FX_ROLE").replace("@OUTS@", str(int(m.get("outputs", 2))))
           .replace("@NOTE@", "Ops::note" if inst else "nullptr").replace("@ISINST@", "true" if inst else "false")
           .replace("@BUSLIST@", ", ".join("{%s, %s, %s}" % (json.dumps(b["id"]), json.dumps(mid + "." + b["id"]),
                                                              json.dumps(b.get("zone") or b["id"])) for b in bus)
                    or "{nullptr, nullptr, nullptr}")
           .replace("@BUS@", "B" if bus else "nullptr").replace("@NBUS@", str(len(bus)))
           .replace("@READ@", "Ops::read" if bus else "nullptr")
           .replace("@IDLE@", "Ops::idle" if m.get("background") else "nullptr"))
    with tempfile.TemporaryDirectory() as tmp:
        cpp, exe = os.path.join(tmp, "check.cpp"), os.path.join(tmp, "check")
        with open(cpp, "w") as f:
            f.write(src)
        extra = ml.sources(m, folder)
        inc = ["-I", folder, "-I", ml.STMLIB_ROOT, "-DTEST"] if m.get("stmlib") else []   # its own tree too
        if o.dir and m.get("kind") == "faust":      # its class names the architecture from the firmware's folders, two up
            inc += ["-I", os.path.join(ml.MODULES_DIR, ml.module_ids()[0])]
        cc = subprocess.run(["c++", "-std=c++17", "-O2", "-Wall", "-Wno-unused-function", "-I", root, "-I", ml.MODULES_DIR]
                            + inc + ["-o", exe, cpp] + extra, capture_output=True, text=True)
        if cc.returncode:
            res["errors"].append("ne compile pas sur l'ordinateur : " + (cc.stderr.strip().splitlines() or ["?"])[0])
            res["compiler"] = cc.stderr[-3000:]
            print("  ✗ compilation\n" + cc.stderr[-1500:])
            print(json.dumps(res, ensure_ascii=False))
            return 1
        warn = [l for l in cc.stderr.splitlines() if "warning:" in l and "/" + mid + "/" in l]
        if warn:
            res["warnings"].append("%d avertissement(s) du compilateur dans le module" % len(warn))
        print("  ✓ compile sur l'ordinateur (%s)" % ops)
        env = dict(os.environ)
        if DATA:
            env["NIDMI_CHECK_DATA"] = DATA
        run = subprocess.run([exe], capture_output=True, text=True, timeout=120, env=env)
    if run.returncode:
        res["errors"].append("l'exécution s'arrête (code %d) : %s" % (run.returncode, run.stderr.strip()[:200]))
        print(json.dumps(res, ensure_ascii=False))
        return 1
    r = json.loads(run.stdout.strip().splitlines()[-1])
    res["measures"] = r
    E, W = res["errors"], res["warnings"]
    if not r.get("create"):
        E.append("create() rend null")
    elif r.get("create_news"):
        E.append("create() prend %d fois au tas : sur la carte, la RAM interne — tout l'état dans la mémoire qu'il reçoit" % r["create_news"])
    else:
        res["bytes"] = r["bytes"]
        # 1 MB: Beads' buffers are its hardware's, 768 KB (§415); the PSRAM is shared with kits and streams.
        if r["bytes"] > 1024 * 1024:
            E.append("%d octets : plus de 1 Mo de PSRAM pour un module (ses délais et ses tables ; Faust arrondit un délai à la puissance de deux au-dessus)" % r["bytes"])
        elif r["bytes"] > 32 * 1024:
            W.append("%d octets : au-delà de 32 Ko, l'état ne tient plus dans le cache de la carte (la leçon de freeverb, §209)" % r["bytes"])
        for phase, label in (("sweep", "balayage des paramètres"), ("jumps", "sauts min <-> max")):
            s = r[phase]
            if s["nan"] or s["inf"]:
                E.append("%s : %d NaN, %d infini(s) — un NaN ne quitte jamais une récursion (§229)" % (label, s["nan"], s["inf"]))
            if s["loud"] and o.dir and phase == "jumps" and math.isfinite(s["peak"]):
                # The plainest filter of Faust does it when its cutoff leaps: a user's program is told, not refused.
                W.append("un réglage qui saute d'un bout à l'autre fait une pointe à +%d dB : l'adoucir (en Faust : « : si.smoo » après le curseur)" % round(20 * math.log10(s["peak"])))
            elif s["loud"]:
                E.append("%s : %d échantillon(s) au-delà de +36 dB (crête %.3g)" % (label, s["loud"], s["peak"]))
            if s["news"]:
                E.append("%s : %d allocation(s) dans compute() — interdit sur le chemin audio" % (label, s["news"]))
        if r.get("inst"):
            if r["tail"]["nan"]:
                E.append("notes rapides puis tenue : %d NaN" % r["tail"]["nan"])
            if r["tail"]["peak"] < 1e-4 and r["sweep"]["peak"] < 1e-4:
                if m.get("data") and not DATA:
                    W.append("muet sans ce qu'il lit (%s/<nom>%s) : --data <fichier> pour l'entendre ici" % (
                        m["data"].get("folder", ""), m["data"].get("ext", "")))
                else:
                    E.append("la voix ne sonne jamais (freq, gate, gain : les curseurs de la note ?)")
            if r["released"]["peak"] > 1e-4:
                W.append("10 s après le relâchement, la voix sonne encore (crête %.3g) : la carte ne la libère "
                         "jamais — un bourdon, ou une enveloppe sans Release" % r["released"]["peak"])
        s = r["silence"]
        if s["nan"] or s["inf"]:
            E.append("silence après le %s : %d NaN, %d infini(s)" % ("relâchement" if r.get("inst") else "bruit", s["nan"], s["inf"]))
        if s["denorm"]:
            W.append("silence après le bruit : %d valeur(s) dénormale(s) en sortie — sur la carte, une queue qui coûte" % s["denorm"])
        # A GENERATOR (MESURES §409: Test) sounds with nothing in: silence in, its signal out — by design.
        if r["cleared"]["peak"] > 1e-6 and not m.get("generator"):
            # A user's patch (--dir) may be a drone or a noise on purpose: said, not refused.
            (W if o.dir else E).append("après clear(), le silence ne donne pas le silence (crête %.3g)" % r["cleared"]["peak"])
    if not E:
        print("  ✓ exécuté : %d octets, crête %.3g au balayage, %.3g aux sauts" % (
            r["bytes"], r["sweep"]["peak"], r["jumps"]["peak"]))

    if o.carte:
        try:
            with urllib.request.urlopen("http://%s/api/audio/costs" % o.carte, timeout=5) as f:
                costs = json.load(f)
            c = (costs.get("processes") or {}).get(mid)
            if c is None:
                W.append("la carte ne porte pas ce module (son image ne l'a pas dans sa recette)")
            elif not c.get("measures"):
                W.append("la carte porte ce module mais ne l'a pas encore joué : le placer dans une cue, jouer, relancer")
            else:
                budget = costs.get("budget") or 5000
                res["card"] = {"mean": c["mean"], "p99": c["p99"], "budget": budget,
                               "percent": round(100.0 * c["mean"] / budget, 1)}
                print("  ✓ sur la carte : %.0f cycles/échantillon (p99 %.0f), %.1f %% du cœur 1" % (
                    c["mean"], c["p99"], 100.0 * c["mean"] / budget))
        except Exception as e:  # noqa: BLE001
            W.append("carte injoignable (%s)" % e)
    for w in W:
        print("  ! " + w)
    for e in E:
        print("  ✗ " + e)
    res["ok"] = not E
    print(("  VERT : " if res["ok"] else "  ROUGE : ") + mid)
    print(json.dumps(res, ensure_ascii=False))
    return 0 if res["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
