#!/bin/bash
# Build a module APART from the firmware (spike, MESURES §395):
#   bash scripts/modules/extmod/build.sh <id> <FaustClass> <firmware.elf> <out.nmod>
# Its imports (libm, memcpy, new/delete) are bound to the addresses of THAT firmware's ELF: the
# image runs on that build only (the spike's simplification; an import table would lift it).
set -euo pipefail
ID=$1; CLASS=$2; ELF=$3; OUT=$4
HERE="$(cd "$(dirname "$0")" && pwd)"
T=$(ls -d ~/Library/Arduino15/packages/esp32/tools/esp-x32/*/bin | tail -1)
P=$T/xtensa-esp32s3-elf-
W=$(mktemp -d)
"${P}g++" -Os -mlongcalls -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti \
  -fno-asynchronous-unwind-tables -fno-jump-tables -fno-tree-switch-conversion \
  -fstrict-volatile-bitfields -std=gnu++2b \
  -DMODULE_HEADER="\"../../../src/audio/modules/$ID/$CLASS.h\"" -DMODULE_CLASS=$CLASS \
  -c "$HERE/module_image.cpp" -o "$W/m.o"
DEFS=()
for s in $("${P}nm" -u "$W/m.o" | awk '{print $2}'); do
  a=$("${P}nm" "$ELF" | awk -v s="$s" '$3==s && $2 ~ /[TtWA]/ {print $1; exit}')
  [ -n "$a" ] || { echo "import $s absent du firmware"; exit 1; }
  DEFS+=("--defsym=$s=0x$a")
done
"${P}ld" -T "$HERE/module.ld" -q --no-relax "${DEFS[@]}" --gc-sections -o "$W/m.elf" "$W/m.o"
cp "$W/m.elf" "$OUT.elf"
python3 "$HERE/pack.py" "$W/m.elf" "$OUT"
rm -rf "$W"
