#!/usr/bin/env python3
"""Pack a module linked by build.sh into the image the card loads (MESURES §395-396).

  pack.py <module.elf> <imports> <abi> <out.external>

The image: a head — "NMIM", format 2, the ABI, the link base, the size of its code (where data
starts), its whole size (zeros past the file's bytes: its .bss), the count of words to relocate,
the offset of the module's header, the count of imports —, then the image's bytes, the offsets of
the words to relocate (u32 each), and the names of its imports (NUL-terminated, in their rank).
Every word to relocate is an absolute R_XTENSA_32: into the image (the loader moves it by the
PSRAM's code or data alias), or to an import's placeholder (IMPORT_BASE + 0x1000 * rank: the
loader writes the firmware's address of that name). Nothing else is allowed: an image holds no
address of a firmware. PC-relative relocations need nothing: the code moves as one."""
import struct, sys

R_XTENSA_32 = 1
IMPORT_BASE, IMPORT_STEP = 0x43000000, 0x1000


def main(src, imports_file, abi, out):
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
    head = struct.pack("<4sHHIIIIII", b"NMIM", 2, int(abi), base, text_end - base, image_end - base,
                       len(relocs), sym["nidmi_module_header"] - base, len(imports))
    names = b"".join(n.encode() + b"\0" for n in imports)
    open(out, "wb").write(head + bytes(image) + b"".join(struct.pack("<I", r) for r in relocs) + names)
    print(f"{out}: code {text_end - base} o, données {image_end - text_end} o, {len(relocs)} mots à reloger "
          f"({inside} dans l'image, {calls} vers {len(imports)} imports : {' '.join(imports)})")


if __name__ == "__main__":
    main(*sys.argv[1:5])
