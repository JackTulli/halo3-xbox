#!/usr/bin/env python3
"""Reads every map header on a Halo 3 disc image and prints what each map needs in memory:
total_tags_size (the tag data the game keeps resident), tag_memory_base, and the four
file sections (include/cache/cache_file_header.h: 0x3000-byte big-endian header).

    map_sizes.py <halo3.iso>"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import iso_get  # noqa: E402

SCENARIO = {0: "campaign", 1: "multiplayer", 2: "mainmenu", 3: "shared", 4: "campaign shared"}


def main():
    with open(sys.argv[1], "rb") as f:
        _, files = iso_get.entries(f)
        rows = []
        for path, pos, length in files:
            if not path.lower().endswith(".map"):
                continue
            f.seek(pos)
            h = f.read(0x3000)
            sig, version, file_size = struct.unpack_from(">4sii", h, 0)
            tags_header, tags_offset, total_tags = struct.unpack_from(">III", h, 0x10)
            scenario_type, flags = struct.unpack_from(">hh", h, 0x13C)
            name = h[0x18C:0x18C + 32].split(b"\0")[0].decode("latin-1")
            tag_base, xdk = struct.unpack_from(">II", h, 0x2E8)
            sec_addr = struct.unpack_from(">4i", h, 0x46C)
            secs = [struct.unpack_from(">II", h, 0x47C + 8 * i) for i in range(4)]
            rows.append((path, length, sig, version, total_tags, tag_base, scenario_type, name, secs))
        print(f"{'map':28} {'file MB':>8} {'tags MB':>8} {'tag base':>10}  type        sections (offset, MB)")
        for path, length, sig, version, total_tags, tag_base, st, name, secs in rows:
            sec_text = "  ".join(f"{o:#010x}:{s / 2**20:6.1f}" for o, s in secs)
            print(f"{path:28} {length / 2**20:8.1f} {total_tags / 2**20:8.2f} {tag_base:#010x}  "
                  f"{SCENARIO.get(st, st):11} {sec_text}  [{sig.decode('latin-1')} v{version}]")


if __name__ == "__main__":
    main()
