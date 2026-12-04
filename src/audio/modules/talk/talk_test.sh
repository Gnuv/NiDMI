#!/bin/bash
# talk_test.sh — the card and the computer read alike (MESURES §411): TalkModule.h's read(), compiled here, against
# talk_text.py, on texts that cover numbers, spelled digits, letters, signs and pauses. A digit once said as a
# letter (a name of the module hid the bank's) went unseen: the preview was right, the card was not.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
c++ -std=c++17 -I "$HERE/.." -o "$W/t" "$HERE/talk_test.cpp"
TEXTS=("0" "1" "7" "10" "19" "20" "42" "100" "110" "192" "999" "1000" "2026" "9999" "12345" "04" "c7" "cc:68:c7:a9:04:b4"
       "10.68.180.1" "192.168.1.17" "a-b" "1 2" "x, y")
"$W/t" "${TEXTS[@]}" > "$W/card.txt"
cd "$HERE" && python3 - "$W/card.txt" "${TEXTS[@]}" <<'PY'
import sys
from make_bank import WORDS
from talk_text import tokens
keys = [k for k, _ in WORDS]
card = open(sys.argv[1]).read().splitlines()
bad = 0
for text, line in zip(sys.argv[2:], card):
    want = " ".join("_" if t == " " else ("+" if t.startswith("+") else "") + str(keys.index(t.lstrip("+"))) for t in tokens(text))
    ok = line.strip() == want
    bad += not ok
    print(("  ✓ " if ok else "  ✗ ") + "%-20s %s" % (text, " ".join("_" if t == "_" else ("+" if t[0] == "+" else "") + keys[int(t.lstrip("+"))] for t in line.split())))
    if not ok:
        print("      the computer: " + " ".join(tokens(text)))
print("VERT" if not bad else "ROUGE : %d texte(s)" % bad)
sys.exit(1 if bad else 0)
PY
