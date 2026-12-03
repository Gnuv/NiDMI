#!/usr/bin/env python3
"""Pack a module linked by build.sh into the image the card loads (spike, MESURES §395).

  pack.py <module.elf> <out.nmod>

The image: a 24-byte head — "NMIM", the link base, the size of its code (where data starts),
its whole size (zeros past the file's bytes: its .bss), the count of words to relocate, the
offset of the module header — then the image's bytes, then the offsets of the words to relocate
(u32 each). Every one is an absolute R_XTENSA_32 word: the loader moves the ones that point into
the image (into the code: by the PSRAM's code alias, into the data: by its data alias) and leaves
the others (the firmware's libm, memcpy) where they are. PC-relative relocations need nothing:
the code moves as one."""
import struct, sys

R_XTENSA_32 = 1

def main(src, out):
    b = open(src, "rb").read()
    assert b[:4] == b"\x7fELF" and b[4] == 1 and b[5] == 1, "ELF32 little-endian attendu"
    shoff, = struct.unpack_from("<I", b, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", b, 0x2E)
    secs = [struct.unpack_from("<IIIIIIIIII", b, shoff + i * shentsize) for i in range(shnum)]
    strtab = secs[shstrndx]
    name = lambda s: b[strtab[4] + s[0]:b.index(b"\0", strtab[4] + s[0])].decode()
    # symbols: __text_end, __image_end, nidmi_module_header
    sym = {}
    for s in secs:
        if s[1] == 2:  # SHT_SYMTAB
            st = secs[s[6]]
            for k in range(s[5] // 16):
                nm, val, size, info, other, shndx = struct.unpack_from("<IIIBBH", b, s[4] + k * 16)
                n = b[st[4] + nm:b.index(b"\0", st[4] + nm)].decode()
                sym[n] = val
    base = min(s[3] for s in secs if s[2] & 2 and s[5])     # SHF_ALLOC with a size
    text_end, image_end = sym["__text_end"], sym["__image_end"]
    image = bytearray(image_end - base)
    for s in secs:
        if s[2] & 2 and s[1] == 1:                          # SHF_ALLOC, PROGBITS
            image[s[3] - base:s[3] - base + s[5]] = b[s[4]:s[4] + s[5]]
    relocs = []
    for s in secs:
        if s[1] == 4:                                       # SHT_RELA
            target = secs[s[7]]
            if not target[2] & 2: continue
            for k in range(s[5] // 12):
                off, info, add = struct.unpack_from("<IIi", b, s[4] + k * 12)
                if info & 0xFF == R_XTENSA_32:
                    relocs.append(off - base)
    relocs = sorted(set(relocs))
    inside = sum(1 for r in relocs if base <= struct.unpack_from("<I", image, r)[0] < image_end)
    head = struct.pack("<4sIIIII", b"NMIM", base, text_end - base, image_end - base, len(relocs),
                       sym["nidmi_module_header"] - base)
    open(out, "wb").write(head + bytes(image) + b"".join(struct.pack("<I", r) for r in relocs))
    print(f"{out}: code {text_end - base} o, données {image_end - text_end} o, "
          f"{len(relocs)} mots à reloger ({inside} dans l'image)")

if __name__ == "__main__":
    main(*sys.argv[1:3])
