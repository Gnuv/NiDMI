#!/usr/bin/env python3
"""A Faust .dsp becomes a module of the card (MESURES §284) — nothing else to write. An effect
(2 inputs, 2 outputs) or an INSTRUMENT (§378): one voice, no input, 1 or 2 outputs, and the Faust
convention's `freq`, `gate` (and `gain`, the velocity) sliders — the note, which the card sets.

    python3 scripts/modules/import-faust.py <file.dsp> <id> [--prefix lp] [--label "Low Pass"]
            [--family filter] [--license mit] [--author "…"] [--class FaustLowpass]

-> src/audio/modules/<id>/ : the .dsp (copied there if it was elsewhere), its C++ class
(`faust -lang cpp -single -ftz 2 -scn FaustDsp`, the architecture src/audio/faust/faust-arch.h.in)
and module.json. The parameters come from the sliders (`faust -json`): bounds, default, step,
[unit:…], [scale:log]. Imported again, a module keeps what was written by hand in its
module.json — labels, faceplate, provenance — and takes the sliders' bounds anew.

The compiler: `faust` on the PATH, or FAUST=<its bin/faust> (installed in ~/Applications/Faust).
Prints JSON on its last line ({"ok":…, "id":…, "errors":[…]}) for the build server."""
import argparse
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

ARCH = os.path.join(ml.ROOT, "src", "audio", "faust", "faust-arch.h.in")
FAUST = os.environ.get("FAUST", "faust")


def class_name(mid):
    return "Faust" + "".join(w.capitalize() for w in mid.split("-"))


def sliders(ui):
    """Every input widget of the Faust UI tree, in order."""
    for it in ui:
        if it.get("type") in ("vgroup", "hgroup", "tgroup"):
            yield from sliders(it.get("items", []))
        elif it.get("type") in ("hslider", "vslider", "nentry", "button", "checkbox"):
            yield it


def bargraphs(ui):
    """Every OUTPUT widget (a bargraph): what the module says to the scripts' bus (§380)."""
    for it in ui:
        if it.get("type") in ("vgroup", "hgroup", "tgroup"):
            yield from bargraphs(it.get("items", []))
        elif it.get("type") in ("hbargraph", "vbargraph"):
            yield it


def meta_of(it):
    out = {}
    for m in it.get("meta", []) or []:
        out.update(m)
    return out


def param_id(label):
    s = re.sub(r"[^a-z0-9_]+", "_", label.strip().lower()).strip("_")
    return s if s and s[0].isalpha() else "p_" + s


def run(cmd, cwd=None):
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=cwd)
    if r.returncode:
        raise RuntimeError((r.stderr or r.stdout).strip() or "faust a échoué")
    return r.stdout


def main():
    a = argparse.ArgumentParser()
    a.add_argument("dsp")
    a.add_argument("id")
    a.add_argument("--prefix")
    a.add_argument("--label")
    a.add_argument("--family", default="other")
    a.add_argument("--license", default="proprietary")
    a.add_argument("--author", default="NiDMI")
    a.add_argument("--origin", default="own")
    a.add_argument("--class", dest="cls")
    a.add_argument("--voices", type=int, help="an instrument: the voices a block gets by default")
    a.add_argument("--dir", help="the folder of modules to write into (default: the firmware's, src/audio/modules) — "
                                 "an external lives outside it (MESURES §397)")
    o = a.parse_args()

    errors = []
    mid = o.id
    if not ml.ID_RE.match(mid):
        errors.append("id « %s » : des minuscules, des chiffres et des tirets" % mid)
    if not os.path.isfile(o.dsp):
        errors.append("fichier introuvable : %s" % o.dsp)
    if errors:
        print(json.dumps({"ok": False, "id": mid, "errors": errors}, ensure_ascii=False))
        return 1

    folder = os.path.join(o.dir or ml.MODULES_DIR, mid)
    os.makedirs(folder, exist_ok=True)
    dsp_name = os.path.basename(o.dsp)
    dsp = os.path.join(folder, dsp_name)
    if os.path.abspath(o.dsp) != os.path.abspath(dsp):
        shutil.copyfile(o.dsp, dsp)

    old = {}
    if os.path.isfile(os.path.join(folder, "module.json")):
        with open(os.path.join(folder, "module.json"), encoding="utf-8") as f:
            old = json.load(f)
    cls = o.cls or old.get("class") or class_name(mid)
    header = cls + ".h"

    try:
        libs = run([FAUST, "--dspdir"]).strip()
        with tempfile.TemporaryDirectory() as tmp:
            run([FAUST, "-I", libs, "-json", "-O", tmp, "-o", "x.cpp", dsp])
            with open(os.path.join(tmp, dsp_name + ".json"), encoding="utf-8") as f:
                fj = json.load(f)
        # From the architecture's folder: the generated code says its options, a bare name.
        run([FAUST, "-I", libs, "-lang", "cpp", "-single", "-ftz", "2", "-cn", cls, "-scn", "FaustDsp",
             "-a", os.path.basename(ARCH), "-o", os.path.abspath(os.path.join(folder, header)),
             os.path.abspath(dsp)], cwd=os.path.dirname(ARCH))
        version = run([FAUST, "--version"]).splitlines()[0]
    except (RuntimeError, OSError) as e:
        print(json.dumps({"ok": False, "id": mid, "errors": ["Faust : " + str(e)]}, ensure_ascii=False))
        return 1

    # The architecture is src/audio/faust/FaustArch.h, two folders up: the generated class and
    # each ffunction("…", "FaustArch.h", "") name it bare.
    path = os.path.join(folder, header)
    with open(path, encoding="utf-8") as f:
        code = f.read()
    code = code.replace('#include "FaustArch.h"', '#include "../../faust/FaustArch.h"')
    code = re.sub(r"Compilation options: -a [^ ]+faust-arch\.h\.in", "Compilation options: -a faust-arch.h.in", code)
    with open(path, "w", encoding="utf-8") as f:
        f.write(code)

    # AN INSTRUMENT (§378): one voice — no input, and the Faust convention's freq and gate (gain,
    # the velocity, optional). Those three are the NOTE, set by the card, never parameters.
    labels = {it["label"] for it in sliders(fj.get("ui", []))}
    role = "inst" if fj.get("inputs") == 0 and {"freq", "gate"} <= labels else "fx"
    kept = {p.get("zone") or p["id"]: p for p in old.get("params", [])}
    params = []
    for it in sliders(fj.get("ui", [])):
        meta = meta_of(it)
        zone = it["label"]
        if role == "inst" and zone in ml.VOICE_ZONES:
            continue
        was = kept.get(zone, {})
        p = {"id": was.get("id") or param_id(zone), "zone": zone, "label": was.get("label") or zone,
             "min": it.get("min", 0), "max": it.get("max", 1), "def": it.get("init", 0),
             "step": it.get("step", 0.01)}
        if it["type"] in ("button", "checkbox"):
            p.update({"min": 0, "max": 1, "def": 0, "step": 1})
        if meta.get("unit"):
            p["unit"] = meta["unit"]
        if meta.get("scale") == "log" or was.get("scale") == "log":
            p["scale"] = "log"
        if was.get("options"):              # a menu written by hand: one name per integer, min to max
            p["options"] = was["options"]
        params.append(p)
    # The order is the cue's (fx=<id>:<block>:<group>:<v1>:<v2>…): imported again, a module keeps
    # its own; Faust lists its sliders by label. New sliders go after.
    order = [p.get("zone") or p["id"] for p in old.get("params", [])]
    params.sort(key=lambda p: order.index(p["zone"]) if p["zone"] in order else len(order))

    m = {
        "id": mid,
        "label": o.label or old.get("label") or fj.get("name") or mid,
        "role": role,
        "family": old.get("family") or o.family,
        "kind": "faust",
        "source": dsp_name,
        "class": cls,
        "header": header,
        "prefix": o.prefix or old.get("prefix") or re.sub(r"[^a-z0-9]", "", mid)[:4],
        "inputs": fj.get("inputs"),
        "outputs": fj.get("outputs"),
        "params": params,
    }
    # EVERY NEW MODULE IS AN EXTERNAL (Gaël 04/12, MESURES §418): built apart, loaded from storage; a module already in the
    # firmware stays there until someone moves it. Kept on --again (it was dropped).
    if old.get("external", not old):
        m["external"] = True
    if role == "inst":
        v = old.get("voices") or {"def": 4, "max": ml.VOICES_MAX}
        if o.voices:
            v = {"def": max(1, min(o.voices, ml.VOICES_MAX)), "max": max(v.get("max", ml.VOICES_MAX), min(o.voices, ml.VOICES_MAX))}
        m["voices"] = v
    # ITS OUTPUTS TO THE SCRIPTS' BUS (§380): its bargraphs, read by r("<id>.<output>").
    kept_bus = {b.get("zone") or b["id"]: b for b in old.get("bus", [])}
    bus = []
    for it in bargraphs(fj.get("ui", [])):
        was = kept_bus.get(it["label"], {})
        b = {"id": was.get("id") or param_id(it["label"]), "zone": it["label"], "min": it.get("min", 0), "max": it.get("max", 1)}
        if was.get("label"):
            b["label"] = was["label"]
        bus.append(b)
    if bus:
        m["bus"] = bus
    if old.get("ui"):
        m["ui"] = old["ui"]
    m["provenance"] = old.get("provenance") or {
        "tool": "faust", "origin": o.origin, "license": o.license, "author": o.author}
    m["provenance"]["compiler"] = version
    for k in ("upstream", "generator"):
        if k in old:
            m[k] = old[k]

    errors = ml.check(m, folder)
    with open(os.path.join(folder, "module.json"), "w", encoding="utf-8") as f:
        json.dump(m, f, ensure_ascii=False, indent=2)
        f.write("\n")
    for e in errors:
        print("  ! " + e)
    print("  %s : %d paramètre(s), %s" % (folder, len(params), header))
    print(json.dumps({"ok": not errors, "id": mid, "errors": errors, "params": len(params)}, ensure_ascii=False))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
