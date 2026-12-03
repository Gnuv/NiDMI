#!/bin/bash
# Build an EXTERNAL: a module built apart from the firmware (MESURES §395-397, §403):
#   bash scripts/externals/build.sh <module folder | id of src/audio/modules> <out.external>
# The folder holds its module.json and the Faust class import-faust.py drew from its .dsp
# (import-faust.py --dir <where> for a module that is not the firmware's). What the module IS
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
IFS='|' read -r ID CLASS HEADER < <(python3 "$HERE/describe.py" "$SRC" "$W/descriptor.gen.h")
# Its class, where it stands: the architecture named from the folder's own place (two up) becomes a bare name.
sed 's|#include "../../faust/FaustArch.h"|#include "FaustArch.h"|' "$SRC/$HEADER" > "$W/$HEADER"
"${P}g++" -O3 -mlongcalls -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti \
  -fno-asynchronous-unwind-tables -fno-jump-tables -fno-tree-switch-conversion \
  -fstrict-volatile-bitfields -std=gnu++2b \
  -I "$W" -I "$ROOT/src/audio/modules" -I "$ROOT/src/audio/faust" \
  -DMODULE_HEADER="\"$HEADER\"" -DMODULE_CLASS=$CLASS \
  -c "$HERE/module_image.cpp" -o "$W/m.o"
OFFERED=$(grep -o '^  {"[^"]*"' "$ROOT/src/audio/modules/Imports.cpp" | cut -d'"' -f2)
DEFS=(); : > "$W/imports"; i=0
for s in $("${P}nm" -u "$W/m.o" | awk '{print $2}'); do
  grep -qx "$s" <<<"$OFFERED" || { echo "$ID appelle $s, que le firmware n'offre pas (src/audio/modules/Imports.cpp)"; exit 1; }
  DEFS+=("--defsym=$s=$(printf '0x%x' $((0x43000000 + 0x1000 * i)))")
  echo "$s" >> "$W/imports"; i=$((i + 1))
done
"${P}ld" -T "$HERE/module.ld" -q --no-relax "${DEFS[@]}" --gc-sections -o "$W/m.elf" "$W/m.o"
ABI=$(grep -o 'constexpr uint16_t ABI = [0-9]*' "$ROOT/src/audio/modules/Imports.h" | awk '{print $NF}')
python3 "$HERE/pack.py" "$W/m.elf" "$W/imports" "$ABI" "$SRC" "$OUT"
