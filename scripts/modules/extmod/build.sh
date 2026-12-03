#!/bin/bash
# Build a module APART from the firmware (MESURES §395-396):
#   bash scripts/modules/extmod/build.sh <id> <FaustClass> <out.nmod>
# What it calls in the firmware (libm, memcpy, new/delete) is left to be bound BY NAME when the
# card loads it (src/audio/modules/Imports.cpp): each import is linked to a placeholder address,
# IMPORT_BASE + 0x1000 * its rank, that pack.py and the loader recognise. A name the firmware does
# not offer refuses the module here.
set -euo pipefail
ID=$1; CLASS=$2; OUT=$3
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
T=$(ls -d ~/Library/Arduino15/packages/esp32/tools/esp-x32/*/bin | tail -1)
P=$T/xtensa-esp32s3-elf-
W=$(mktemp -d)
[ -n "${NIDMI_KEEP:-}" ] && echo "travail gardé : $W" || trap 'rm -rf "$W"' EXIT
"${P}g++" -O3 -mlongcalls -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti \
  -fno-asynchronous-unwind-tables -fno-jump-tables -fno-tree-switch-conversion \
  -fstrict-volatile-bitfields -std=gnu++2b \
  -DMODULE_HEADER="\"../../../src/audio/modules/$ID/$CLASS.h\"" -DMODULE_CLASS=$CLASS \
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
python3 "$HERE/pack.py" "$W/m.elf" "$W/imports" "$ABI" "$OUT"
