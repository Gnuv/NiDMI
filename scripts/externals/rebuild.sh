#!/bin/bash
# Rebuild an EXTERNAL from the source it carries (MESURES §405): an image built for another ABI, or
# calling a name this firmware no longer offers, is refused by the card — its module's folder, a ZIP
# at the end of the image, is built again against THIS firmware's sources:
#   bash scripts/externals/rebuild.sh <in.external> <out.external>
# The source alone travels: a Faust module carries its .dsp AND the class drawn from it, so Faust
# itself is not needed here (only the toolchain build.sh uses). A name the firmware no longer
# offers still refuses it: then its source is to be changed by hand (unzip it).
set -euo pipefail
IN=$1; OUT=$2
HERE="$(cd "$(dirname "$0")" && pwd)"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
SRC=$(python3 - "$IN" "$W" <<'PY'
import struct, sys, zipfile
b = open(sys.argv[1], "rb").read()
if b[:4] != b"NMIM":
    sys.exit("pas un external")
version, = struct.unpack_from("<H", b, 4)
if version < 3:
    sys.exit("external du format %d : il ne porte pas sa source — le reconstruire depuis le dossier de son module" % version)
source, = struct.unpack_from("<I", b, 32)
if not source:
    sys.exit("cet external ne porte pas sa source")
import io, json, os
z = zipfile.ZipFile(io.BytesIO(b[len(b) - source:]))
if z.namelist() == ["module.json"]:                    # "every_card" (§515): Talk
    sys.exit("cet external voyage sans sa source — bash scripts/externals/build.sh %s <sortie>, depuis le depot" % json.loads(z.read("module.json"))["id"])
mid = json.loads(z.read("module.json"))["id"]          # build.sh wants the folder named after it
z.extractall(os.path.join(sys.argv[2], mid))
print(os.path.join(sys.argv[2], mid))
PY
)
bash "$HERE/build.sh" "$SRC" "$OUT"
