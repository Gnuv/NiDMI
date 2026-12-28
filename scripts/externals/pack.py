#!/usr/bin/env python3
"""Pack a module linked by build.sh into the image the card loads (MESURES §395-396).

  pack.py <module.elf> <imports> <abi> <module folder> <out.external> [<web folder>]

The image: a head — "NMIM", format 3, the ABI, the link base, the size of its code (where data
starts), its whole size (zeros past the file's bytes: its .bss), the count of words to relocate,
the offset of the module's header, the count of imports, the size of its source —, then the image's
bytes, the offsets of the words to relocate (u32 each), the names of its imports (NUL-terminated, in
their rank), and its SOURCE (§405): the module's folder, a ZIP — module.json, the .dsp, the class.
(Its module.json alone for a module that says "every_card".) The card never reads it; it travels with the image (storage, .composition, .instrument) so that an
external a later firmware refuses can be rebuilt (rebuild.sh). `unzip -l x.external` lists it.
And its version for the BROWSER (§406), `web/<id>.wasm` and `web/<id>.json` in the same ZIP —
the same source compiled by the app's build-web.py: a simulated card, the relay, a WAM host play it
(left out when the whole would pass what a card takes, CARD_MAX).
Every word to relocate is an absolute R_XTENSA_32: into the image (the loader moves it by the
PSRAM's code or data alias), or to an import's placeholder (IMPORT_BASE + 0x1000 * rank: the
loader writes the firmware's address of that name). Nothing else is allowed: an image holds no
address of a firmware. PC-relative relocations need nothing: the code moves as one."""
import io, json, os, struct, sys, zipfile

R_XTENSA_32 = 1
IMPORT_BASE, IMPORT_STEP = 0x43000000, 0x1000
CARD_MAX = 1024 * 1024       # what a card takes for one external, storage or SD


def source_zip(folder, web=None, only=None):
    """The module's folder, its subfolders too (a C++ module's sources, mi/…: §408) — no hidden file, no
    build output, not its web/ (that travels apart, below) —, DEFLATED (Elements' sources: 2.1 MB stored,
    more than an AMYboard's storage; the card never reads them), at a fixed date and in a sorted order: the
    same folder gives the same bytes with the same zlib — an image rebuilt from its own source is the same
    image."""
    buf = io.BytesIO()
    names = []
    for top, dirs, files in os.walk(folder):
        dirs[:] = sorted(d for d in dirs if not d.startswith(".") and not (top == folder and d == "web"))
        rel = os.path.relpath(top, folder)
        names += [n if rel == "." else rel.replace(os.sep, "/") + "/" + n for n in files
                  if not n.startswith(".") and not n.endswith((".o", ".elf", ".external"))]
    if only:
        names, web = [only], None
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in sorted(names):
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.external_attr = 0o644 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, open(os.path.join(folder, name), "rb").read())
        for name in sorted(os.listdir(web)) if web else []:
            info = zipfile.ZipInfo("web/" + name, date_time=(2026, 1, 1, 0, 0, 0))
            info.external_attr = 0o644 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, open(os.path.join(web, name), "rb").read())
    return buf.getvalue()


def main(src, imports_file, abi, folder, out, web=None):
    b = open(src, "rb").read()
    imports = [l.strip() for l in open(imports_file) if l.strip()]
    assert b[:4] == b"\x7fELF" and b[4] == 1 and b[5] == 1, "ELF32 little-endian attendu"
    shoff, = struct.unpack_from("<I", b, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", b, 0x2E)
    secs = [struct.unpack_from("<IIIIIIIIII", b, shoff + i * shentsize) for i in range(shnum)]
    sym = {}
    for s in secs:
        if s[1] == 2:  # SHT_SYMTAB
            st = secs[s[6]]
            for k in range(s[5] // 16):
                nm, val = struct.unpack_from("<II", b, s[4] + k * 16)
                sym[b[st[4] + nm:b.index(b"\0", st[4] + nm)].decode()] = val
    base = min(s[3] for s in secs if s[2] & 2 and s[5])     # SHF_ALLOC with a size
    text_end, image_end = sym["__text_end"], sym["__image_end"]
    image = bytearray(image_end - base)
    for s in secs:
        if s[2] & 2 and s[1] == 1:                          # SHF_ALLOC, PROGBITS
            image[s[3] - base:s[3] - base + s[5]] = b[s[4]:s[4] + s[5]]
    relocs = set()
    for s in secs:
        if s[1] == 4 and secs[s[7]][2] & 2:                 # SHT_RELA of an allocated section
            for k in range(s[5] // 12):
                off, info, _ = struct.unpack_from("<IIi", b, s[4] + k * 12)
                if info & 0xFF == R_XTENSA_32:
                    relocs.add(off - base)
    relocs = sorted(relocs)
    inside = calls = 0
    for r in relocs:
        v, = struct.unpack_from("<I", image, r)
        if base <= v <= image_end: inside += 1      # <=: a pointer one past the end of an array
        elif IMPORT_BASE <= v < IMPORT_BASE + IMPORT_STEP * len(imports): calls += 1
        else: sys.exit("mot absolu 0x%x à +0x%x : ni dans l'image ni un import" % (v, r))
    # "every_card" (§515): an external put on every card goes with its module.json alone, which the app and the server read —
    # Talk's word bank would travel three times. Its source and its browser build stay in the repositories.
    bare = json.load(open(os.path.join(folder, "module.json"), encoding="utf-8")).get("every_card")
    source = source_zip(folder, web, only="module.json") if bare else source_zip(folder, web)
    fixed = 36 + len(image) + 4 * len(relocs) + sum(len(n.encode()) + 1 for n in imports)
    if web and not bare and fixed + len(source) > CARD_MAX:     # Elements: the app has this browser build in its own folder
        source = source_zip(folder)
        print("  ! sans sa version pour le navigateur : l'external dépasserait les 1024 Ko qu'une carte accepte")
    if fixed + len(source) > CARD_MAX:
        sys.exit("external de %d Ko : une carte en accepte 1024 au plus" % ((fixed + len(source)) // 1024))
    head = struct.pack("<4sHHIIIIIII", b"NMIM", 3, int(abi), base, text_end - base, image_end - base,
                       len(relocs), sym["nidmi_module_header"] - base, len(imports), len(source))
    names = b"".join(n.encode() + b"\0" for n in imports)
    open(out, "wb").write(head + bytes(image) + b"".join(struct.pack("<I", r) for r in relocs) + names + source)
    print(f"{out}: code {text_end - base} o, données {image_end - text_end} o, {len(relocs)} mots à reloger "
          f"({inside} dans l'image, {calls} vers {len(imports)} imports : {' '.join(imports)}), source {len(source)} o")


if __name__ == "__main__":
    main(*sys.argv[1:7])
