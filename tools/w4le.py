#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""w4le.py VMM32.VXD NAME OUT.bin [--calls] - one VxD out of Windows 9x's VMM32.VXD, laid out flat.

For reading how a VxD of Windows behaves (docs/design.md section 15 was
written with it). VMM32.VXD is a W4 file: a W3 file (a directory of LE
modules) cut into 8 KB pieces, each packed with DoubleSpace's "DS" scheme.
The module NAME (VTD, VPICD, ...) is loaded with object n at n * 10000h and
its internal fixups applied, so that addresses in the output read as
object:offset (for modules whose objects are below 64 KB each, which
leaves out VMM itself). With --calls every VxD call (int 20h, service, device)
becomes an indirect call through "device << 16 | service", which keeps a
disassembler in step:

    tools/w4le.py VMM32.VXD VTD vtd.bin --calls
    objdump -D -b binary -m i386 -M intel --start-address=0x10000 vtd.bin

Run it with python3 -I. A W3 file (already unpacked) is taken as well.
"""
import struct
import sys


def ds_unpack(src, want):
    """One piece: bits from the low end. 01 and 10 are literals, 00 and 11 copies with a 6, 8 or 12 bit distance."""
    out = bytearray()
    pos = 0
    end = len(src) * 8

    def get(k):
        nonlocal pos
        v = 0
        for i in range(k):
            b = pos >> 3
            v |= ((src[b] >> (pos & 7)) & 1 if b < len(src) else 0) << i
            pos += 1
        return v

    while len(out) < want and pos < end:
        c = get(2)
        if c == 2:
            out.append(get(7))
            continue
        if c == 1:
            out.append(get(7) | 0x80)
            continue
        if c == 0:
            off = get(6)
        elif get(1) == 0:
            off = get(8) + 64
        else:
            off = get(12) + 320
            if off == 4415:         # a marker, no data
                continue
        z = 0
        while get(1) == 0:
            z += 1
            if z > 16:
                raise ValueError("bad length")
        n = (1 << z) + get(z) + 1
        if off == 0 or off > len(out):
            raise ValueError("bad distance")
        for _ in range(n):
            out.append(out[-off])
    return bytes(out[:want])


def w3_of(d):
    """The W3 file and where its offsets count from."""
    if d[:2] == b"W3":
        return d, 0
    o = struct.unpack_from("<I", d, 0x3C)[0]
    if d[o:o + 2] == b"W3":
        return d, 0
    if d[o:o + 2] != b"W4":
        raise SystemExit("neither a W4 nor a W3 file")
    size, n = struct.unpack_from("<HH", d, o + 4)
    offs = list(struct.unpack_from("<%dI" % n, d, o + 16)) + [len(d)]
    out = bytearray()
    for i in range(n):
        c = d[offs[i]:offs[i + 1]]
        out += c if len(c) == size else ds_unpack(c, size)
    return bytes(out), o


def load(d, delta, name):
    le = None
    for i in range(struct.unpack_from("<H", d, 4)[0]):
        nm, off, _ = struct.unpack_from("<8sII", d, 16 + i * 16)
        if nm == name.ljust(8).encode():
            le = off - delta
    if le is None or d[le:le + 2] != b"LE":
        raise SystemExit("no module " + name)

    def u32(o):
        return struct.unpack_from("<I", d, le + o)[0]

    pages, psize, last = u32(0x14), u32(0x28), u32(0x2C)
    objtab, nobj, pagemap = u32(0x40), u32(0x44), u32(0x48)
    fixpt, fixrt, data = u32(0x68), u32(0x6C), u32(0x80) - delta
    img = bytearray(0x10000 * (nobj + 1))
    where = {}
    for i in range(nobj):
        size, _, flags, first, count, _ = struct.unpack_from("<6I", d, le + objtab + i * 24)
        print("object %d: %Xh bytes, flags %Xh" % (i + 1, size, flags), file=sys.stderr)
        for k in range(count):
            pg = first + k
            e = d[le + pagemap + (pg - 1) * 4:le + pagemap + pg * 4]
            pn = (e[0] << 16) | (e[1] << 8) | e[2]
            n = last if pn == pages else psize
            a = (i + 1) * 0x10000 + k * psize
            img[a:a + n] = d[data + (pn - 1) * psize:data + (pn - 1) * psize + n]
            where[pg] = a
    for pg in range(1, pages + 1):
        s, e = struct.unpack_from("<II", d, le + fixpt + (pg - 1) * 4)
        p, end = le + fixrt + s, le + fixrt + e
        while p < end:
            st, fl = d[p], d[p + 1]
            p += 2
            if fl & 3:
                raise SystemExit("a fixup that is not internal")
            if st & 0x20:
                cnt = d[p]
                p += 1
                srcs = None
            else:
                srcs = [struct.unpack_from("<h", d, p)[0]]
                p += 2
            if fl & 0x40:
                obj = struct.unpack_from("<H", d, p)[0]
                p += 2
            else:
                obj = d[p]
                p += 1
            to = 0
            if (st & 0xF) != 2:
                to = struct.unpack_from("<I" if fl & 0x10 else "<H", d, p)[0]
                p += 4 if fl & 0x10 else 2
            if srcs is None:
                srcs = list(struct.unpack_from("<%dh" % cnt, d, p))
                p += 2 * cnt
            for so in srcs:
                a = where[pg] + so
                if so < 0:
                    continue        # it began on the page before and was done there
                if (st & 0xF) == 7:
                    struct.pack_into("<I", img, a, obj * 0x10000 + to)
                elif (st & 0xF) == 8:
                    struct.pack_into("<i", img, a, obj * 0x10000 + to - (a + 4))
    return img


def calls(img):
    i = 0x10000
    while i < len(img) - 6:
        if img[i] == 0xCD and img[i + 1] == 0x20 and img[i + 5] == 0 and 0 < img[i + 4] < 0x50 and (img[i + 3] & 0x7F) < 3:
            img[i:i + 2] = b"\xff\x15"
            i += 6
        else:
            i += 1


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    d, delta = w3_of(open(sys.argv[1], "rb").read())
    img = load(d, delta, sys.argv[2])
    if "--calls" in sys.argv[4:]:
        calls(img)
    open(sys.argv[3], "wb").write(img)


if __name__ == "__main__":
    main()
