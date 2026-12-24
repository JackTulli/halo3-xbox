#!/usr/bin/env python3
"""xbe_demand_table.py <halo3.exe> <halo3.map> <objects.txt>: the pages of zeroed data (.bss) that lie wholly in the
game's own units, written into the program's xbox_demand_table (port/xbox/src/nx_demand.c), which gives them back to
the kernel at start-up and commits each again at its first touch.

The game's own units: CMakeFiles/halo3_game.dir and the console's overrides of them (xbe/obj). A unit whose file name
is also one of the port's own (the SDK's, the runtime's, the console's, nxdk's) counts as the port's: those are touched
in interrupts."""
import re
import struct
import sys

MAGIC = struct.pack("<4L", 0x4E4D4544, 0x41542D44, 0x2D454C42, 0x38394248)
RANGES = 32
PAGE = 4096


def owners(objects):
    game, other = set(), set()
    for line in open(objects):
        path = line.strip()
        if path:
            (game if "/halo3_game.dir/" in path or "/xbe/obj/" in path else other).add(path.rsplit("/", 1)[-1])
    return game - other


def bss_symbols(map_path):
    symbols, sections = [], []
    for line in open(map_path, errors="replace"):
        m = re.match(r"\s*([0-9a-f]{4}):([0-9a-f]{8})\s+([0-9a-f]+)H\s+(\S+)", line)
        if m:
            sections.append((int(m[1], 16), int(m[2], 16), int(m[3], 16), m[4]))
            continue
        m = re.match(r"\s*([0-9a-f]{4}):([0-9a-f]{8})\s+(\S+)\s+([0-9a-f]{8,16})\s+(?:f\s+)?(?:i\s+)?(\S+)\s*$", line)
        if m:
            symbols.append((int(m[4], 16), m[3], m[5], int(m[1], 16), int(m[2], 16)))
    base = {section: address - offset for address, _, _, section, offset in symbols}
    section, offset, size, _ = next(s for s in sections if s[3] == ".bss")
    begin = base[section] + offset
    inside = sorted(s for s in symbols if begin <= s[0] < begin + size)
    table = next((s[0] for s in symbols if s[1] == "_xbox_demand_table"), None)
    return begin, begin + size, inside, table


def main():
    exe, map_path, objects = sys.argv[1:4]
    game = owners(objects)
    begin, end, inside, table = bss_symbols(map_path)
    if table is None:
        sys.exit("xbe_demand_table: no xbox_demand_table in the map")
    runs = []
    for index, (address, _, unit, _, _) in enumerate(inside):
        after = inside[index + 1][0] if index + 1 < len(inside) else end
        own = unit in game
        if runs and runs[-1][2] == own:
            runs[-1][1] = after
        else:
            runs.append([address, after, own])
    # (a symbol's end is taken for the next one's start: an object without a name of its own between two would be
    # taken for the first's; the port's objects without names stand among the port's)
    pages = [((a + PAGE - 1) & ~(PAGE - 1), b & ~(PAGE - 1)) for a, b, own in runs if own]
    pages = sorted((p for p in pages if p[1] - p[0] >= 2 * PAGE), key=lambda p: p[0] - p[1])[:RANGES]
    pages.sort()
    data = bytearray(open(exe, "rb").read())
    if data.count(MAGIC) != 1:
        sys.exit("xbe_demand_table: the table's mark is there %d times" % data.count(MAGIC))
    at = data.index(MAGIC)
    # the mark's address in the file is the map's
    pe = struct.unpack_from("<L", data, 0x3C)[0]
    count, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    image = struct.unpack_from("<L", data, pe + 24 + 28)[0]
    for index in range(count):
        header = pe + 24 + optional + 40 * index
        virtual, raw_size, raw = struct.unpack_from("<3L", data, header + 12)
        if raw <= at < raw + raw_size:
            if image + virtual + at - raw != table:
                sys.exit("xbe_demand_table: the mark is at %08x, the map says %08x" % (image + virtual + at - raw, table))
            break
    struct.pack_into("<L", data, at + 16, len(pages))
    for index, (a, b) in enumerate(pages):
        struct.pack_into("<2L", data, at + 20 + 8 * index, a, b)
    open(exe, "wb").write(data)
    print("xbe_demand_table: %d KB of the game's zeroed data in %d ranges, of %d KB" %
          (sum(b - a for a, b in pages) // 1024, len(pages), (end - begin) // 1024))


main()
