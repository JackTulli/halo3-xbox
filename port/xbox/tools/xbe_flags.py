#!/usr/bin/env python3
"""Clears the "limit to 64 MB" initialisation flag of an XBE (bit 2 of the word at 0x124), which cxbe sets.

With the flag set, the kernel hides everything above 64 MB from the title, on a console or an emulator that has
128 MB. The console build takes its memory pool from the upper 64 MB when they are there
(port/xbox/src/nx_kernel.c, reserve_pool_high); on a 64 MB console the flag changes nothing.

Writes the title ID.
xbe_flags.py <default.xbe> <title id>
TitleID: 4D5307E6
"""

import struct
import sys

BASE_ADDRESS = 0x104
CERTIFICATE_ADDRESS = 0x118
INIT_FLAGS = 0x124
LIMIT_64_MB = 0x4
CERTIFICATE_TITLE_ID = 0x8


def main():
    path = sys.argv[1]
    with open(path, "r+b") as f:
        if f.read(4) != b"XBEH":
            sys.exit(f"{path}: not an XBE")
        f.seek(INIT_FLAGS)
        flags, = struct.unpack("<I", f.read(4))
        f.seek(INIT_FLAGS)
        f.write(struct.pack("<I", flags & ~LIMIT_64_MB))
        print(f"xbe_flags: initialisation flags {flags:#x} -> {flags & ~LIMIT_64_MB:#x}")
        if len(sys.argv) > 2:
            f.seek(BASE_ADDRESS)
            base, = struct.unpack("<I", f.read(4))
            f.seek(CERTIFICATE_ADDRESS)
            cert, = struct.unpack("<I", f.read(4))
            f.seek(cert - base + CERTIFICATE_TITLE_ID)
            f.write(struct.pack("<I", int(sys.argv[2], 16)))
            print(f"xbe_flags: title ID -> {sys.argv[2]}")


if __name__ == "__main__":
    main()
