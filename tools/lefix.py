#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""lefix.py FILE.vxd - make Open Watcom wlink's `system win_vxd` output loadable.

Every LE object gets the EXECUTABLE flag (0x0004) and relocation base
address 0: without them Windows 9x's VMM refuses the file (a VxD is flat,
every object starts at linear base 0). The LE format is the public
IBM/Microsoft linear executable format.
"""
import struct, sys

path = sys.argv[1]
d = bytearray(open(path, "rb").read())
if d[:2] != b"MZ":
    sys.exit("not an MZ executable")
off, = struct.unpack_from("<I", d, 0x3C)
if d[off:off + 2] != b"LE":
    sys.exit("no LE header")
objtab, nobj = struct.unpack_from("<II", d, off + 0x40)
for i in range(nobj):
    p = off + objtab + 24 * i
    vsize, base, flags = struct.unpack_from("<III", d, p)
    struct.pack_into("<II", d, p + 4, 0, flags | 4)
    print("%s: object %d: size %#x base %#x -> 0, flags %#06x -> %#06x" % (path, i + 1, vsize, base, flags, flags | 4))
open(path, "wb").write(d)
