"""What a module is, read and checked (MESURES §284): shared by generate-registry.py,
import-faust.py and check-module.py. A module is a folder src/audio/modules/<id>/ holding its
module.json; see src/audio/modules/Module.h and MODULES_PORTAGE.md."""
import hashlib
import json
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MODULES_DIR = os.path.join(ROOT, "src", "audio", "modules")

ID_RE = re.compile(r"^[a-z0-9]+(-[a-z0-9]+)*$")
PREFIX_RE = re.compile(r"^[a-z][a-z0-9]{0,5}$")
PARAM_RE = re.compile(r"^[a-z][a-z0-9_]*$")
CARD_NAME_MAX = 15            # CcMap: char cible[16]
PARAMS_MAX = 32               # FaustModule ZONES_MAX: a whole front panel — a port exposes ALL its settings
PARAMS_MAX_CPP = 40           # a C++ module: the mold's layers took it past 32 (§468); the card sizes its tables on the largest (§386)
ROLES = {"fx", "inst"}
VOICES_MAX = 8                # Instruments::VOICES_MAX
VOICE_ZONES = ("freq", "gate", "gain")   # an instrument's voice: the Faust convention (§378)
BUS_MAX = 4                   # Module.h BUS_MAX: its outputs to the scripts' bus (§380)
REG_NAME_MAX = 31             # FluxRegistry::NAME_LENGTH
KINDS = {"faust", "cpp"}
# The project's rule (27/12, CATALOGUE_SYNTHESES.md §6): permissive licences, or our own, anywhere; the LGPL in an
# external only, which carries its sources; never the GPL.
LICENSES = {"proprietary", "mit", "bsd-2-clause", "bsd-3-clause", "isc", "zlib", "apache-2.0", "bsl-1.0", "stk-4.3",
            "unlicense", "public-domain", "cc0-1.0"}
LICENSES_EXTERNAL = {"lgpl-2.1", "lgpl-3.0"}
# The pictures the app's grid knows how to draw (js/ui/block-view.js), and the parameters each reads.
PICTURES = {"lowpass": ("f", "q"), "decay": ("decay", "damp", "wet")}
# What the card declares of a module (GET /api/audio/modules): module.json without the build's fields.
BUILD_ONLY = {"kind", "source", "class", "header", "sources", "stmlib", "needs", "background", "heavy", "faust", "web_memory",
              "every_card"}
# A C++ module may carry sources of its own ("sources": globs in its folder, compiled with it) and use
# the stmlib of Mutable Instruments ("stmlib": true) — the firmware's own copy, src/stmlib/ (it was the
# PlaitsDSP library's until Plaits left the firmware, §414), built with -DTEST (its portable C:
# construire.sh). MESURES §384.
# It may also compile ANOTHER module's sources ("needs": ["rings"], and "sources": ["../rings/…"]):
# construire.sh then keeps that folder, compiled once, without registering its module. MESURES §385.
# "background": true — it has an idle(h), its main loop's work, run on core 0 (Module.h). MESURES §387.
STMLIB_ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "src")
STMLIB_SOURCES = ("stmlib/dsp/units.cpp", "stmlib/dsp/atan.cpp", "stmlib/utils/random.cpp")


def includes(m, folder):
    """Where a C++ module with "stmlib" finds what it names from a tree's root: its own (plaits/dsp/...), those of
    the modules it `needs` (dx7 names Plaits' the same way), stmlib's."""
    if not m.get("stmlib"):
        return []
    needs = [os.path.join(MODULES_DIR, n) for n in m.get("needs") or []]
    return [x for d in [folder] + needs + [STMLIB_ROOT] for x in ("-I", d)] + ["-DTEST"]


def sources(m, folder):
    """A C++ module's own sources and, with "stmlib", stmlib's: the files the bench links."""
    import glob
    out = []
    for g in m.get("sources") or []:
        out += sorted(glob.glob(os.path.join(folder, g)))
    if m.get("stmlib"):
        out += [os.path.join(STMLIB_ROOT, f) for f in STMLIB_SOURCES]
    return out


def module_ids(firmware=False):
    """Every folder of src/audio/modules that holds a module.json, sorted. `firmware`: only those a firmware may
    carry — not an EXTERNAL ONLY ("external": true in its module.json, MESURES §414: Plaits), built apart and
    loaded from storage, never compiled into an image."""
    if not os.path.isdir(MODULES_DIR):
        return []
    ids = sorted(d for d in os.listdir(MODULES_DIR)
                 if os.path.isfile(os.path.join(MODULES_DIR, d, "module.json")))
    return [d for d in ids if not (firmware and external_only(d))]


def external_only(mid):
    """An external only: no firmware carries it (MESURES §414)."""
    try:
        return bool(load(mid).get("external"))
    except (OSError, ValueError):
        return False


def load(mid):
    with open(os.path.join(MODULES_DIR, mid, "module.json"), encoding="utf-8") as f:
        return json.load(f)


def card_name(m, p):
    return m["prefix"] + "_" + p["id"]


def check(m, folder=None):
    """The list of what is wrong with a module.json (empty: it is fine)."""
    e = []
    mid = m.get("id", "")
    if not ID_RE.match(mid):
        e.append("id « %s » : des minuscules, des chiffres et des tirets" % mid)
    if folder and os.path.basename(folder.rstrip("/")) != mid:
        e.append("le dossier doit porter l'id (« %s »)" % mid)
    if not m.get("label"):
        e.append("label manquant")
    if m.get("role") not in ROLES:
        e.append("role « %s » : seulement %s pour l'instant" % (m.get("role"), sorted(ROLES)))
    if m.get("kind") not in KINDS:
        e.append("kind « %s » : %s" % (m.get("kind"), sorted(KINDS)))
    if not PREFIX_RE.match(m.get("prefix", "")):
        e.append("prefix « %s » : une lettre puis 0 à 5 lettres ou chiffres" % m.get("prefix"))
    if m.get("role") == "inst":
        if m.get("inputs", 0) != 0 or m.get("outputs") not in (1, 2):
            e.append("un instrument est UNE voix : 0 entrée, 1 ou 2 sorties")
        v = m.get("voices") or {}
        try:
            if not 1 <= int(v.get("def", 0)) <= int(v.get("max", 0)) <= VOICES_MAX:
                e.append("voices : 1 <= def <= max <= %d" % VOICES_MAX)
        except (TypeError, ValueError):
            e.append("voices : {\"def\": …, \"max\": …}, des entiers")
    elif m.get("inputs", 2) != 2 or m.get("outputs", 2) != 2:
        e.append("un effet est stéréo : 2 entrées, 2 sorties (Faust : process = fx, fx;)")
    if not m.get("class"):
        e.append("class manquante (la classe C++)")
    if not m.get("header"):
        e.append("header manquant (le .h de la classe)")
    elif folder and not os.path.isfile(os.path.join(folder, m["header"])):
        e.append("header « %s » absent du dossier" % m["header"])
    params = m.get("params")
    if not isinstance(params, list) or not params:
        e.append("params : au moins un paramètre")
        params = []
    pmax = PARAMS_MAX_CPP if m.get("kind") == "cpp" else PARAMS_MAX
    if len(params) > pmax:
        e.append("au plus %d paramètres" % pmax)
    seen = set()
    for p in params:
        pid = p.get("id", "")
        if not PARAM_RE.match(pid):
            e.append("paramètre « %s » : minuscules, chiffres, _" % pid)
        if pid in seen:
            e.append("paramètre « %s » en double" % pid)
        seen.add(pid)
        if pid == "volume":
            e.append("« volume » est le gain du bloc, pas un paramètre de module")
        if m.get("role") == "inst" and (pid in VOICE_ZONES or m.get("kind") == "faust" and p.get("zone") in VOICE_ZONES):
            e.append("« %s » : freq, gate et gain sont la NOTE de la voix, pas des paramètres" % pid)
        if m.get("prefix") and len(card_name(m, p)) > CARD_NAME_MAX:
            e.append("« %s » : %d caractères au plus pour le nom de carte" % (card_name(m, p), CARD_NAME_MAX))
        try:
            lo, hi, d = float(p["min"]), float(p["max"]), float(p["def"])
            if not lo < hi:
                e.append("« %s » : min < max" % pid)
            if not lo <= d <= hi:
                e.append("« %s » : le défaut hors des bornes" % pid)
            if p.get("scale") == "log" and lo <= 0:
                e.append("« %s » : une échelle log exige min > 0" % pid)
            if "options" in p:      # named values (§384): one name per integer from min to max
                o = p["options"]    # a name, or { "label", "family" }: its family groups the menu (§414)
                if not isinstance(o, list) or len(o) != int(hi - lo) + 1 or lo != int(lo) or p.get("step") != 1:
                    e.append("« %s » : options = un nom par entier de min à max, step 1" % pid)
                elif not all(isinstance(x, str) and x or isinstance(x, dict) and isinstance(x.get("label"), str)
                             and x["label"] and isinstance(x.get("family", ""), str) for x in o):
                    e.append("« %s » : une option est un nom, ou { \"label\": …, \"family\": … }" % pid)
            if "labels" in p:       # its name follows a menu of the module: one name per option of it
                by = next((q for q in params if q.get("id") == p["labels"].get("by")), {})
                if not by.get("options") or len(p["labels"].get("names") or []) != len(by["options"]):
                    e.append("« %s » : labels = { \"by\": un paramètre à options, \"names\": un nom par option }" % pid)
        except (KeyError, TypeError, ValueError):
            e.append("« %s » : min, max et def numériques" % pid)
        if m.get("kind") == "faust" and not p.get("zone"):
            e.append("« %s » : zone (le libellé du curseur Faust) manquante" % pid)
    bus = m.get("bus") or []
    if len(bus) > BUS_MAX:
        e.append("au plus %d sorties vers le bus des scripts" % BUS_MAX)
    for b in bus:
        if not ID_RE.match(str(b.get("id", ""))):
            e.append("bus « %s » : des minuscules, des chiffres et des tirets" % b.get("id"))
        elif len(mid) + 1 + len(b["id"]) > REG_NAME_MAX:
            e.append("bus « %s.%s » : %d caractères au plus (le registre des scripts)" % (mid, b["id"], REG_NAME_MAX))
        if m.get("kind") == "faust" and not b.get("zone"):
            e.append("bus « %s » : zone (le libellé du bargraph Faust) manquante" % b.get("id"))
    pic = m.get("picture")
    if pic is not None:
        if pic.get("type") not in PICTURES:
            e.append("picture.type « %s » : %s (ou pas d'image : la grille montre ses paramètres)" % (pic.get("type"), sorted(PICTURES)))
        else:
            for role in PICTURES[pic["type"]]:
                if pic.get(role) not in seen:
                    e.append("picture.%s : l'id d'un paramètre du module" % role)
    # THE SNAPSHOT FIELD (SnapshotFieldCore.h): which settings a note takes at its strike only ("still": moved while it sounds, they jump),
    # which are the block's alone ("out"), which a drawn snapshot leaves as they are ("keep"). Unsaid: the app's rule.
    for k, ids in (m.get("snapshotField") or {}).items():
        if k not in ("still", "out", "keep") or not isinstance(ids, list):
            e.append("snapshotField.%s : still, out ou keep, une liste de paramètres" % k)
        else:
            e += ["snapshotField.%s : « %s » n'est pas un paramètre du module" % (k, i) for i in ids if i not in seen]
    prov = m.get("provenance") or {}
    lic = str(prov.get("license", "")).lower()
    if lic in LICENSES_EXTERNAL and not m.get("external"):
        e.append("provenance.license « %s » : dans un external seulement (\"external\": true)" % lic)
    elif lic not in LICENSES and lic not in LICENSES_EXTERNAL:
        e.append("provenance.license « %s » : une licence permissive (%s)" % (lic, ", ".join(sorted(LICENSES))))
    if not prov.get("author"):
        e.append("provenance.author manquant")
    return e


def declared(m):
    """What the card declares of it."""
    return {k: v for k, v in m.items() if k not in BUILD_ONLY}


def contract_seen(header, sources):
    """What a module's browser build takes from Module.h (MESURES 514): the contract, not the registry below it
    (after Modules.gen.h: the firmware's own), without comments nor layout. A type always counts; a constant or
    an inline function only when `sources`, the module's text, or something that counts names it."""
    cut = header.find('#include "Modules.gen.h"')
    if cut < 0:
        return header                         # not the header we know: all of it counts
    text = re.sub(r'("(?:[^"\\\n]|\\.)*")|/\*.*?\*/|//[^\n]*', lambda m: m.group(1) or " ", header[:cut], flags=re.S)
    text = re.sub(r"^[ \t]*#pragma once.*$", "", text, flags=re.M)
    # What only the image of an external compiles (§515): the browser takes the other branch.
    text = re.sub(r"^#ifdef NIDMI_EXTERNAL_IMAGE\b.*?(?:^#else\b[^\n]*\n(.*?))?^#endif[^\n]*$",
                  lambda m: m.group(1) or "", text, flags=re.S | re.M)
    items, depth, start = [], 0, 0
    body = re.sub(r"}\s*$", "", text.strip())       # the namespace: its items one by one
    body = re.sub(r"\bnamespace Modules\s*{", ";", body)
    for i, c in enumerate(body):
        depth += (c == "{") - (c == "}")
        if depth == 0 and (c == ";" or (c == "}" and not re.match(r"\s*;", body[i + 1:]))):
            items.append(" ".join(body[start:i + 1].split()))
            start = i + 1
    items.append(" ".join(body[start:].split()))
    kept, waiting = [], []
    for it in items:
        m = re.match(r"(?:constexpr|inline)\b[^={;]*?\(\s*\*\s*(\w+)|(?:constexpr|inline)\b[^=({;]*?(\w+)\s*[=({;\[]", it)
        if m:
            waiting.append((m.group(1) or m.group(2), it))
        elif it.strip("; "):
            kept.append(it)
    seen = sources + "\n" + "\n".join(kept)
    more = True
    while more:
        more = [w for w in waiting if re.search(r"\b%s\b" % w[0], seen)]
        waiting = [w for w in waiting if w not in more]
        kept += [w[1] for w in more]
        seen = "\n".join(w[1] for w in more)
    return "\n".join(kept)


def source_fingerprint(mid):
    """What the browser's build of a module is made from (MESURES 388): every file of its folder
    (module.json, its Faust or C++ and what it imports there) and of the modules it `needs`,
    hashed with their paths, and for a C++ module what its browser shim takes from Module.h
    (contract_seen) — build-web.py writes it into engines/card-modules/<id>.json, and check-module.py
    refuses a module whose wasm was built from another source. stmlib (outside the firmware) is not in it."""
    m = load(mid)
    h = hashlib.sha256()
    texts = []
    for name in [mid] + sorted(set(m.get("needs") or []) - {mid}):
        folder = os.path.join(MODULES_DIR, name)
        for base, dirs, files in os.walk(folder):
            dirs[:] = sorted(d for d in dirs if not d.startswith(".") and d != "__pycache__")
            for fn in sorted(files):
                if fn.startswith(".") or fn.endswith(".pyc"):
                    continue
                path = os.path.join(base, fn)
                rel = os.path.relpath(path, MODULES_DIR).replace(os.sep, "/")
                with open(path, "rb") as f:
                    data = f.read()
                h.update(rel.encode() + b"\0" + str(len(data)).encode() + b"\0" + data)
                texts.append(data.decode("utf-8", "replace"))
    if m.get("kind") == "cpp":
        with open(os.path.join(MODULES_DIR, "Module.h"), encoding="utf-8") as f:
            data = contract_seen(f.read(), "\n".join(texts)).encode()
        h.update(b"Module.h\0" + str(len(data)).encode() + b"\0" + data)
        if any('"../VoiceKit.h"' in t for t in texts):      # what the hand-written voices share
            with open(os.path.join(MODULES_DIR, "VoiceKit.h"), "rb") as f:
                h.update(b"VoiceKit.h\0" + f.read())
    return "sha256:" + h.hexdigest()
