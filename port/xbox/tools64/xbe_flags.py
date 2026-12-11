#!/usr/bin/env python3
"""Clears the "limit to 64 MB" initialisation flag of an XBE (bit 2 of the word at 0x124), which cxbe sets.

With the flag set, the kernel hides everything above 64 MB from the title, on a console or an emulator that has
128 MB. The console build takes its memory pool from the upper 64 MB when they are there
(port/xbox/src/nx_kernel.c, reserve_pool_high); on a 64 MB console the flag changes nothing.

    xbe_flags.py <default.xbe>
"""

import struct
import sys

INIT_FLAGS = 0x124
LIMIT_64_MB = 0x4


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


if __name__ == "__main__":
    main()
