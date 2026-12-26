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

With --user, a USER'S .dsp (the app's « Faust » engine, scripts/cartes/patches.mjs), written as Faust
is written anywhere: the files it imports travel with it; one or two inputs, one or two outputs, a
generator, no slider at all are made a module by a wrapper of its own (`wrapper`); a slider's long
name is cut to what the card holds; its module.json is made anew each time, nothing in it is by hand.
It hears MIDI by the names of the .nms scripts, without parentheses: note.in, vel.in, ctl.in(74), bend.in,
touch.in, polytouch.in, pgm.in, their units too, and note.freq, note.gate (`midi_text`).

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


def short_id(label, prefix, taken):
    """A slider's id within what the card holds of a name (« prefix_id », CARD_NAME_MAX)."""
    room = ml.CARD_NAME_MAX - len(prefix) - 1
    pid = param_id(label)
    if pid in ml.VOICE_ZONES or pid == "volume":      # an effect's « freq »; the block's own gain
        pid = "p_" + pid
    out, n = pid[:room].rstrip("_"), 2
    while out in taken:
        out, n = pid[:room - len(str(n))].rstrip("_") + str(n), n + 1
    return out


# ── MIDI, AS THE .nms SCRIPTS SAY IT ──
# Each name is a Faust environment, added to the program that uses it. What it reads is a slider the card already sets,
# marked [nidmi:midi]: never in the rack. « / »: one slider, whatever the group it is used in.
MIDI_FAUST = {
    "note": 'note = environment { freq = hslider("/freq", 440, 0, 20000, 0.01); gate = button("/gate"); in = rint(69 + 12 * log(max(freq, 1) / 440) / log(2)); };',
    "vel": 'vel = environment { in = rint(hslider("/gain", 0, 0, 1, 0.001) * 127); };',
    "bend": 'bend = environment { in = hslider("/bend[nidmi:midi]", 0, -1, 1, 0.0001) * 8192; };',
    "touch": 'touch = environment { in = hslider("/pressure[nidmi:midi]", 0, 0, 1, 0.001) * 127; };',
    "polytouch": 'polytouch = environment { in = hslider("/pressure[nidmi:midi]", 0, 0, 1, 0.001) * 127; };',
    "pgm": 'pgm = environment { in = max(0, hslider("/program[nidmi:midi]", 0, 0, 128, 1) - 1); };',
    "ctl": 'ctl = environment { %sin(n) = hslider("/cc%%n[nidmi:midi]", 0, 0, 127, 1); };',
}
SLIDE = 'in(74) = hslider("/slide[nidmi:midi]", 0, 0, 1, 0.001) * 127; '     # a voice's own CC 74 (MPE)
MIDI_MEMBERS = {"note": ("in", "freq", "gate")}
MIDI_USE = re.compile(r"(?<![\w.])(note|vel|ctl|bend|touch|polytouch|pgm)\s*\.\s*([A-Za-z_]\w*)")


def bare_text(text):
    """The program without its comments and strings, each character in its place."""
    return re.sub(r"//[^\n]*|/\*.*?(?:\*/|\Z)|\"[^\"\n]*\"?", lambda m: re.sub(r"[^\n]", " ", m.group()), text, flags=re.S)


def midi_used(text, name):
    """The MIDI names a program uses and does not define itself: {name: its members}. A fault is said with its line."""
    code, used = bare_text(text), {}
    for m in MIDI_USE.finditer(code):
        who, what = m.groups()
        if re.search(r"(?m)(^|;)\s*%s\s*=" % who, code):
            continue
        said, after = "%s.%s" % (who, what), code[m.end():].lstrip()

        def fault(why):
            raise RuntimeError("%s:%d : ERROR : %s" % (name, code.count("\n", 0, m.start()) + 1, why))
        if what == "out":
            fault("%s : un programme Faust n'envoie pas de MIDI (un script ou un patch Pure Data, si)" % said)
        members = MIDI_MEMBERS.get(who, ("in",))
        if what not in members:
            fault("%s n'existe pas ici : %s" % (said, ", ".join("%s.%s" % (who, x) for x in members)))
        if who != "ctl" and after.startswith("("):
            fault("%s s'écrit sans parenthèses ; le canal est celui de la piste" % said)
        if who == "ctl":
            if not after.startswith("("):
                fault("ctl.in attend un contrôleur : ctl.in(74)")
            depth = 0
            for c in after:
                depth += (c in "([{") - (c in ")]}")
                if depth == 0:
                    break
                if c == "," and depth == 1:
                    fault("ctl.in prend le contrôleur seul, ctl.in(74) ; le canal est celui de la piste")
            if not after[1:].strip().strip(")").strip():
                fault("ctl.in attend un contrôleur : ctl.in(74)")
        used.setdefault(who, set()).add(what)
    return used


def midi_text(used, inst):
    return "".join("\n" + (MIDI_FAUST[w] % (SLIDE if inst else "") if w == "ctl" else MIDI_FAUST[w]) for w in sorted(used)) + "\n"


def is_voice(fj):
    """An instrument: no input, and a note's gate — with its freq by the convention, alone when it is note.gate."""
    found = {it["label"] for it in sliders(fj.get("ui", []))}
    return fj.get("inputs") == 0 and "gate" in found and ("freq" in found or fj.get("nidmi_note", False))


def heard_by_midi(it):
    return meta_of(it).get("nidmi") == "midi"


def wrapper(main, fj):
    """The module made of a user's .dsp that is not one as it stands: its text, or None (nothing to add)."""
    ins, outs = fj.get("inputs"), fj.get("outputs")
    ui = list(sliders(fj.get("ui", [])))
    inst = is_voice(fj)
    bare = not [it for it in ui if not (inst and it["label"] in ml.VOICE_ZONES)]
    if ins not in (0, 1, 2) or outs not in (1, 2):
        raise RuntimeError("%s entrée(s) et %s sortie(s) : une ou deux de chaque (un instrument, un générateur : aucune entrée)" % (ins, outs))
    if inst:
        body = "p"
    elif ins == 0:                                     # it sounds by itself: added to what enters
        body = "_,_,(p%s) :> _,_" % (" <: _,_" if outs == 1 else "")
    else:
        body = {(1, 1): "p,p", (1, 2): "+ : *(0.5) : p", (2, 1): "p <: _,_", (2, 2): "p"}[ins, outs]
    if "freq" not in {it["label"] for it in ui} and inst:      # a drum: note.gate alone
        body = "p : attach(_, hslider(\"/freq\", 440, 0, 20000, 0.01))" + ("" if outs == 1 else ", _")
    if not bare and body == "p":
        return None
    return ("// Written by import-faust.py: « %s » as a module of NiDMI.\n" % main
            + ('p = component("%s")%s;\n' % (main, " : par(i, %d, *(level))" % outs if bare else ""))   # a module has one setting at least
            + ('level = hslider("level", 1, 0, 1, 0.01);\n' if bare else "")
            + "process = %s;\n" % body)


def run(cmd, cwd=None):
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=cwd)
    if r.returncode:
        raise RuntimeError((r.stderr or r.stdout).strip() or "faust a échoué")
    return r.stdout


OWN_LIBS = "nidmi-lib"


def own_libs(libs, folder):
    """`os.osc` reads a sine of 256 KB, not interpolated: for a user's .dsp, the two Faust libraries that say so are
    given again and win over the originals (Faust: the last -I), in the module's folder (its browser build reads them too) — a sine of 2 048,
    interpolated. platform.lib says it may be « reimplemented to globally change the SR and the tablesize »."""
    to = os.path.join(folder, OWN_LIBS)
    os.makedirs(to, exist_ok=True)
    for name, was, now in (("platform.lib", r"^tablesize = 1 << 16;", "tablesize = 1 << 11;"),
                           ("oscillators.lib", r"^osc = oscsin;", "osc = osci;")):
        with open(os.path.join(libs, name), encoding="utf-8") as f:
            text = f.read()
        text, n = re.subn(was, now, text, flags=re.M)
        if n != 1:
            raise RuntimeError("%s de cette version de Faust : « %s » introuvable" % (name, was))
        text = "\n".join(l for l in text.splitlines() if l.strip() and not l.lstrip().startswith("//"))
        with open(os.path.join(to, name), "w", encoding="utf-8") as f:
            f.write("// From the Faust libraries, GRAME (their licence, in the original: LGPL with exception), changed for NiDMI.\n" + text + "\n")
    return to


def take_user(dsp, folder):
    """A user's .dsp and the files of its own it imports, copied into the module's folder (emptied first).
    Compiled where it stands before anything is written: a fault is said with its file and its line.
    -> the files (absolute, the .dsp first), what Faust says of it, the path of what is compiled in its place or None."""
    here, name = os.path.dirname(dsp), os.path.basename(dsp)
    if '"' in name or "\\" in name:
        raise RuntimeError("le nom du fichier ne porte ni guillemet ni barre oblique")
    libs = os.path.realpath(run([FAUST, "--dspdir"]).strip())
    with open(dsp, encoding="utf-8") as f:
        source = f.read()
    used, inst = midi_used(source, name), False
    while True:
        with tempfile.TemporaryDirectory() as tmp:
            given = dsp
            if used:                                   # the same lines, the MIDI names after them
                given = os.path.join(os.path.realpath(tmp), name)
                with open(given, "w", encoding="utf-8") as f:
                    f.write(source + midi_text(used, inst))
            try:
                run([FAUST, "-I", libs, "-I", here, "-json", "-O", tmp, "-o", "x.cpp", given], cwd=here)
            except RuntimeError as e:
                raise RuntimeError(str(e).replace(os.path.dirname(given) + os.sep, "").replace(here + os.sep, "")) from None
            with open(os.path.join(tmp, name + ".json"), encoding="utf-8") as f:
                fj = json.load(f)
        fj["nidmi_note"] = "gate" in used.get("note", ())
        if inst or "ctl" not in used or not is_voice(fj):
            break
        inst = True                                    # a voice's CC 74 is its own
    if used and not is_voice(fj):
        alone = sorted("%s.%s" % (w, x) for w in used if w != "ctl" for x in used[w])
        if fj.get("inputs") and alone:
            raise RuntimeError("%s : pour un instrument, sans entrée audio. Un effet n'entend que les contrôleurs, ctl.in(n)" % ", ".join(alone))
        if alone:
            raise RuntimeError("%s sans note.gate : le programme ne saurait pas quand la note commence et finit" % ", ".join(alone))
    text = wrapper(name if not used else "nidmi-source.dsp", fj)
    seen, twice = set(), set()
    for it in sliders(fj.get("ui", [])):
        (twice if it["label"] in seen else seen).add(it["label"])
    if twice:
        raise RuntimeError("deux curseurs du même nom : %s. Un nom différent pour chacun" % ", ".join("« %s »" % t for t in sorted(twice)))
    root, files = os.path.realpath(here), [dsp]
    for f in fj.get("library_list", []):
        f = os.path.realpath(os.path.join(here, f))
        if f.startswith(libs + os.sep) or f == os.path.realpath(dsp):
            continue
        if not f.startswith(root + os.sep):
            raise RuntimeError("%s : un fichier importé doit être à côté du .dsp, ou dans un dossier à côté" % os.path.basename(f))
        files.append(os.path.join(here, os.path.relpath(f, root)))
    shutil.rmtree(folder, ignore_errors=True)
    for f in files:
        to = os.path.join(folder, os.path.relpath(f, here))
        os.makedirs(os.path.dirname(to), exist_ok=True)
        shutil.copyfile(f, to)
    if used:
        given = os.path.join(folder, "nidmi-source.dsp")
        with open(given, "w", encoding="utf-8") as f:
            f.write(source + "\n// Written by import-faust.py: the MIDI names, as the .nms scripts say them." + midi_text(used, inst))
    if text is None:
        return files, fj, given if used else None
    path = os.path.join(folder, "nidmi-module.dsp")
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    return files, fj, path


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
    a.add_argument("--user", action="store_true", help="a user's .dsp, as Faust is written anywhere (with --dir)")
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
    files = None
    if o.user:
        try:
            files, user_fj, wrapped = take_user(os.path.abspath(o.dsp), folder)
        except (RuntimeError, OSError) as e:
            print(json.dumps({"ok": False, "id": mid, "errors": [str(e)]}, ensure_ascii=False))
            return 1
        main_name, o.dsp = os.path.basename(o.dsp), wrapped or os.path.join(folder, os.path.basename(o.dsp))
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
        # A user's tables stand in the module's state (-it): nothing static, nothing on the heap.
        own = ["-I", own_libs(libs, os.path.abspath(folder)), "-it"] if o.user else []
        with tempfile.TemporaryDirectory() as tmp:
            run([FAUST, "-I", libs] + own + ["-json", "-O", tmp, "-o", "x.cpp", dsp])
            with open(os.path.join(tmp, dsp_name + ".json"), encoding="utf-8") as f:
                fj = json.load(f)
        # From the architecture's folder: the generated code says its options, a bare name.
        run([FAUST, "-I", libs] + own + ["-lang", "cpp", "-single", "-ftz", "2", "-cn", cls, "-scn", "FaustDsp",
             "-a", os.path.basename(ARCH), "-o", os.path.abspath(os.path.join(folder, header)),
             os.path.abspath(dsp)], cwd=os.path.dirname(ARCH))
        version = run([FAUST, "--version"]).splitlines()[0]
    except (RuntimeError, OSError) as e:
        print(json.dumps({"ok": False, "id": mid, "errors": ["Faust : " + str(e)]}, ensure_ascii=False))
        return 1

    if o.user:
        fj["name"] = user_fj.get("name")
        with open(os.path.join(folder, header), encoding="utf-8") as f:
            if "ftbl" not in f.read():                 # no table: nothing of them was read
                shutil.rmtree(os.path.join(folder, OWN_LIBS))

    # The architecture is src/audio/faust/FaustArch.h, two folders up: the generated class and
    # each ffunction("…", "FaustArch.h", "") name it bare.
    path = os.path.join(folder, header)
    with open(path, encoding="utf-8") as f:
        code = f.read()
    code = code.replace('#include "FaustArch.h"', '#include "../../faust/FaustArch.h"')
    # Faust 2.88, -ftz 2: a one-pole filter's flush reads the bits of « -x », which has no address. Its exponent is x's.
    code = re.sub(r"reinterpret_cast<int\*>\(&-(\w+)\)", r"reinterpret_cast<int*>(&\1)", code)
    code = re.sub(r"Compilation options: -a [^ ]+faust-arch\.h\.in", "Compilation options: -a faust-arch.h.in", code)
    with open(path, "w", encoding="utf-8") as f:
        f.write(code)

    # AN INSTRUMENT (§378): one voice — no input, and the Faust convention's freq and gate (gain,
    # the velocity, optional). Those three are the NOTE, set by the card, never parameters.
    labels = {it["label"] for it in sliders(fj.get("ui", []))}
    role = "inst" if fj.get("inputs") == 0 and {"freq", "gate"} <= labels else "fx"
    midi_ids = {it["label"] for it in sliders(fj.get("ui", [])) if o.user and heard_by_midi(it)}
    prefix = o.prefix or old.get("prefix") or re.sub(r"[^a-z0-9]", "", mid)[:4]
    kept = {p.get("zone") or p["id"]: p for p in old.get("params", [])}
    params = []
    for it in sliders(fj.get("ui", [])):
        meta = meta_of(it)
        zone = it["label"]
        if role == "inst" and zone in ml.VOICE_ZONES:
            continue
        was = kept.get(zone, {})
        p = {"id": was.get("id") or (zone if zone in midi_ids else short_id(zone, prefix, {q["id"] for q in params}) if o.user else param_id(zone)), "zone": zone, "label": was.get("label") or zone,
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
        if meta.get("nidmi") == "hidden":     # the card's own (snap: a free voice struck starts at its settings), never a knob
            p["hidden"] = True
        if zone in midi_ids:
            p["midi"] = True
            if zone.startswith("cc"):
                p["cc"] = int(zone[2:])
                p["label"] = "CC " + zone[2:]
                if not 0 <= p["cc"] <= 127:
                    print(json.dumps({"ok": False, "id": mid, "errors": ["ctl.in(%s) : un contrôleur va de 0 à 127" % zone[2:]]}, ensure_ascii=False))
                    return 1
        params.append(p)
    params.sort(key=lambda p: bool(p.get("midi") or p.get("hidden")))           # the rack's first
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
        "prefix": prefix,
        "inputs": fj.get("inputs"),
        "outputs": fj.get("outputs"),
        "params": params,
    }
    # EVERY NEW MODULE IS AN EXTERNAL (Gaël 04/12, MESURES §418): built apart, loaded from storage; a module already in the
    # firmware stays there until someone moves it. Kept on --again (it was dropped).
    if old.get("external", not old):
        m["external"] = True
    if o.user:
        m["faust"] = {"patch": main_name}
        if role == "fx" and user_fj.get("inputs") == 0:
            m["generator"] = True                      # it sounds with nothing in, by design
        nv = re.search(r"\[nvoices:\s*(\d+)\]", json.dumps(fj.get("meta", [])))   # Faust's own: declare options "[nvoices:8]"
        o.voices = o.voices or (int(nv.group(1)) if nv else None)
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
    for k in ("upstream", "generator", "snapshotField"):
        if k in old:
            m[k] = old[k]

    errors = ml.check(m, folder)
    with open(os.path.join(folder, "module.json"), "w", encoding="utf-8") as f:
        json.dump(m, f, ensure_ascii=False, indent=2)
        f.write("\n")
    for e in errors:
        print("  ! " + e)
    print("  %s : %d paramètre(s), %s" % (folder, len(params), header))
    print(json.dumps({"ok": not errors, "id": mid, "errors": errors, "params": len(params), **({"files": files} if files else {})}, ensure_ascii=False))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
