#!/bin/bash
# Build an EXTERNAL: a module built apart from the firmware (MESURES §395-397, §403):
#   bash scripts/externals/build.sh <module folder | id of src/audio/modules> <out.external>
# The folder holds its module.json and the Faust class import-faust.py drew from its .dsp
# (import-faust.py --dir <where> for a module that is not the firmware's) — or a C++ class (kind "cpp",
# §408) and its "sources", compiled with it as the registry does: "stmlib" (the firmware's src/stmlib, -DTEST), and
# "needs" another module's folder, taken from THIS firmware's src/audio/modules (it is not in the image's
# source: a rebuild finds it there). A static constructor refuses the module (the loader runs none). What the module IS
# travels in the image (describe.py). What it calls in the firmware (libm, memcpy, new/delete) is
# bound BY NAME when the card loads it (src/audio/modules/Imports.cpp): each import is linked to a
# placeholder, IMPORT_BASE + 0x1000 * its rank, that pack.py and the loader recognise. A name the
# firmware does not offer refuses the module here. The module's folder travels in the image, a ZIP at
# its end (§405): rebuild.sh rebuilds an external from it, for a firmware of another ABI.
set -euo pipefail
SRC=$1; OUT=$2
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
case "$SRC" in */*) ;; *) SRC="$ROOT/src/audio/modules/$SRC" ;; esac
T=$(ls -d ~/Library/Arduino15/packages/esp32/tools/esp-x32/*/bin | tail -1)
P=$T/xtensa-esp32s3-elf-
W=$(mktemp -d)
[ -n "${NIDMI_KEEP:-}" ] && echo "travail gardé : $W" || trap 'rm -rf "$W"' EXIT
IFS='|' read -r ID CLASS HEADER KIND IDLE < <(python3 "$HERE/describe.py" "$SRC" "$W/descriptor.gen.h")
CXX=("${P}g++" -O3 -mlongcalls -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti
     -fno-asynchronous-unwind-tables -fno-jump-tables -fno-tree-switch-conversion
     -fstrict-volatile-bitfields -std=gnu++2b -I "$W" -I "$ROOT/src/audio/modules" -I "$ROOT/src/audio/faust")
OBJS=("$W/m.o")
if [ "$KIND" = cpp ]; then
  # Its class where it stands; what it reaches by "../" (Module.h, what it "needs": ../rings/…) found
  # beside a folder of the work, which this firmware's modules fill: an external out of the firmware's
  # tree reaches them as one in it does.
  mkdir -p "$W/tree/up"
  for f in "$ROOT/src/audio/modules/"*; do ln -s "$f" "$W/tree/$(basename "$f")"; done
  IFS='|' read -r STM ROLE BUS NEEDS < <(python3 -c '
import json,sys; m=json.load(open(sys.argv[1]))
print("|".join(["1" if m.get("stmlib") else "", m.get("role","fx"), "1" if m.get("bus") else "", " ".join(m.get("needs") or [])]))' "$SRC/module.json")
  [ -n "$STM" ] && CXX+=(-I "$ROOT/src" -DTEST)
  CXX+=(-I "$SRC" -I "$W/tree/up")
  for n in $NEEDS; do CXX+=(-I "$ROOT/src/audio/modules/$n"); done   # what it names from the root of the other's tree
  DEFS_OPS=(-DMODULE_CPP -DMODULE_HEADER="\"$SRC/$HEADER\"" -DMODULE_CLASS=$CLASS)
  [ "$ROLE" = inst ] || DEFS_OPS+=(-DMODULE_NOTE=nullptr)
  [ -n "$BUS" ] || DEFS_OPS+=(-DMODULE_READ=nullptr)
  [ -n "$IDLE" ] && DEFS_OPS+=(-DMODULE_IDLE=Ops::idle)
  "${CXX[@]}" "${DEFS_OPS[@]}" -c "$HERE/module_image.cpp" -o "$W/m.o"
  k=0
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    "${CXX[@]}" -I "$(dirname "$f")" -c "$f" -o "$W/s$k.o"; OBJS+=("$W/s$k.o"); k=$((k + 1))
  done < <(python3 -c '
import glob,json,os,sys
sys.path.insert(0, os.path.join(sys.argv[3], "scripts/modules")); import modulelib as ml
m=json.load(open(os.path.join(sys.argv[1], "module.json")))
for g in m.get("sources") or []:
    hit = sorted(glob.glob(os.path.join(sys.argv[1], g))) or sorted(glob.glob(os.path.join(sys.argv[2], "tree", "up", g)))
    if not hit: sys.exit("source introuvable : " + g)
    print("\n".join(hit))
if m.get("stmlib"): print("\n".join(os.path.join(ml.STMLIB_ROOT, f) for f in ml.STMLIB_SOURCES))' "$SRC" "$W" "$ROOT")
else
  # Its class, where it stands: the architecture named from the folder's own place (two up) becomes a bare name.
  sed 's|#include "../../faust/FaustArch.h"|#include "FaustArch.h"|' "$SRC/$HEADER" > "$W/$HEADER"
  "${CXX[@]}" -DMODULE_HEADER="\"$HEADER\"" -DMODULE_CLASS=$CLASS -c "$HERE/module_image.cpp" -o "$W/m.o"
fi
OFFERED=$(grep -o '^  {"[^"]*"' "$ROOT/src/audio/modules/Imports.cpp" | cut -d'"' -f2)
DEFS=(); : > "$W/imports"; i=0
# One object (a Faust module) is linked as it is; a C++ module's sources are merged into one first.
if [ ${#OBJS[@]} -gt 1 ]; then "${P}ld" -r -o "$W/all.o" "${OBJS[@]}"; else cp "$W/m.o" "$W/all.o"; fi
for s in $("${P}nm" -u "$W/all.o" | awk '{print $2}'); do
  grep -qx "$s" <<<"$OFFERED" || { MISSING="${MISSING:-} $s"; continue; }
  DEFS+=("--defsym=$s=$(printf '0x%x' $((0x43000000 + 0x1000 * i)))")
  echo "$s" >> "$W/imports"; i=$((i + 1))
done
[ -z "${MISSING:-}" ] || { echo "$ID appelle$MISSING, que le firmware n'offre pas (src/audio/modules/Imports.cpp)"; exit 1; }
"${P}ld" -T "$HERE/module.ld" -q --no-relax --no-warn-rwx-segments ${DEFS[@]+"${DEFS[@]}"} --gc-sections -o "$W/m.elf" "$W/all.o"
ABI=$(grep -o 'constexpr uint16_t ABI = [0-9]*' "$ROOT/src/audio/modules/Imports.h" | awk '{print $NF}')
# Its version for the browser (§406): the same source, compiled by the app's build-web.py to WebAssembly.
# Without Faust (or emscripten) here, the one it already carries (an external being rebuilt) travels again.
APP="${NIDMI_APP:-$HOME/Documents/OSC CRReaM/nidmi}"
WEB=""
# A C++ module by emscripten (§408), with its sources and stmlib, as build-web.py builds the firmware's.
EMCC="${EMCC:-$HOME/emsdk/upstream/emscripten/emcc}"
if [ "$KIND" = faust ] || [ "$KIND" = cpp ]; then
  if { { [ "$KIND" = faust ] && command -v faust >/dev/null; } || { [ "$KIND" = cpp ] && [ -x "$EMCC" ]; }; } \
     && [ -f "$APP/scripts/modules/build-web.py" ]; then
    python3 "$APP/scripts/modules/build-web.py" --folder "$SRC" --out "$W/web" >/dev/null && WEB="$W/web"
  elif [ -d "$SRC/web" ]; then
    WEB="$SRC/web"
  fi
fi
[ -n "$WEB" ] || echo "  ! $ID : sans version pour le navigateur (Faust ou emscripten, et build-web.py de l'app, NIDMI_APP)"
python3 "$HERE/pack.py" "$W/m.elf" "$W/imports" "$ABI" "$SRC" "$OUT" $WEB
