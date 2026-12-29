#!/usr/bin/env python3
"""xbe_demand_table.py <halo3.exe> <halo3.map> <objects.txt> [function-order.txt]: the pages of zeroed data (.bss) that
lie wholly in the game's own units, written into the program's xbox_demand_table (port/xbox/src/nx_demand.c), which
gives them back to the kernel at start-up and commits each again at its first touch.

With the order file, whose functions are all that games were seen to run, the pages of code that hold none of them and
only the game's own units as well: xbox_code_table, read again from the program's file when one is run.

(On the console of 64 MB also the few tables of the console's side named in PORT_OWN.)

The game's own units: CMakeFiles/halo3_game.dir and the console's overrides of them (xbe/obj). A unit whose file name
is also one of the port's own (the SDK's, the runtime's, the console's, nxdk's) counts as the port's: those are touched
in interrupts."""
import re
import struct
import sys

MAGIC = struct.pack("<4L", 0x4E4D4544, 0x41542D44, 0x2D454C42, 0x38394248)
RANGES = 32
CODE_MAGIC = struct.pack("<4L", 0x45444F43, 0x41542D44, 0x2D454C42, 0x39394248)
CODE_RANGES = 120
COLD_MAGIC = struct.pack("<4L", 0x444C4F43, 0x41542D44, 0x2D454C42, 0x30304248)
COLD_RANGES = 24
# The tables filled at start-up that a match never looks at again (nx_demand.c, the cold data). Only ones that the
# game's own threads alone use and that hold no kernel object (events, critical sections, transfers in flight).
COLD = ("network_base_memory_globals", "g_global_preferences", "game_state_globals", "xenon_game_state_globals",
        "g_network_http_request_queues", "g_multiplayer_game_hopper_globals", "g_network_banhammer_globals",
        "main_game_globals", "g_gui_error_manager", "g_online_file_manager", "g_network_storage_cache",
        "g_player_marketplace_users", "g_recruiting_search_globals", "g_webstats_globals", "g_pregame_setup_manager",
        "g_precomputed_child_entries", "g_precomputed_child_list_indices")

# (build 110) The console's own zeroed data that a game on this console does not touch: the buffers a map pack is
# installed through (400 KB) and the profiler's table (128 KB), used by ordinary threads only, under a lock or on one
# thread. A file read into them brings their pages in first, as for the game's own (nx_pager.c, xbox_pager_io_begin).
PORT_OWN = {("content.c.obj", "port_install_buffer"), ("content.c.obj", "port_install_package"),
            ("nx_profile.c.obj", "report.sorted")}


def given(symbol, game):
    return symbol[2] in game or (symbol[2], symbol[1].lstrip("_")) in PORT_OWN


def cold_name(symbol):
    m = re.match(r"\?+(\w+)@@", symbol)
    return (m[1] if m else symbol.lstrip("_")) in COLD
PAGE = 4096


def owners(objects):
    game, other = set(), set()
    for line in open(objects):
        path = line.strip()
        if path:
            (game if "/halo3_game.dir/" in path or "/xbe/obj/" in path else other).add(path.rsplit("/", 1)[-1])
    return game - other


def section_symbols(map_path, wanted, mark):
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
    if wanted == ".text":
        # (every piece of the first section)
        section = next(s[0] for s in sections if s[3].startswith(".text"))
        offset, size = 0, max(s[1] + s[2] for s in sections if s[0] == section)
    else:
        section, offset, size, _ = next(s for s in sections if s[3] == wanted)
    begin = base[section] + offset
    inside = sorted(s for s in symbols if begin <= s[0] < begin + size)
    table = next((s[0] for s in symbols if s[1] == mark), None)
    return begin, begin + size, inside, table


def pages_of(inside, end, own_symbol, least, most):
    runs = []
    for index, symbol in enumerate(inside):
        address = symbol[0]
        after = inside[index + 1][0] if index + 1 < len(inside) else end
        own = own_symbol(symbol)
        if runs and runs[-1][2] == own:
            runs[-1][1] = after
        else:
            runs.append([address, after, own])
    # (a symbol's end is taken for the next one's start: an object without a name of its own between two would be
    # taken for the first's; the port's objects without names stand among the port's)
    pages = [((a + PAGE - 1) & ~(PAGE - 1), b & ~(PAGE - 1)) for a, b, own in runs if own]
    pages = sorted((p for p in pages if p[1] - p[0] >= least * PAGE), key=lambda p: p[0] - p[1])[:most]
    pages.sort()
    return pages


def write_table(data, magic, table, pages):
    if data.count(magic) != 1:
        sys.exit("xbe_demand_table: the table's mark is there %d times" % data.count(magic))
    at = data.index(magic)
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


def main():
    exe, map_path, objects = sys.argv[1:4]
    game = owners(objects)
    data = bytearray(open(exe, "rb").read())
    begin, end, inside, table = section_symbols(map_path, ".bss", "_xbox_demand_table")
    if table is None:
        sys.exit("xbe_demand_table: no xbox_demand_table in the map")
    pages = pages_of(inside, end, lambda s: given(s, game), 2, RANGES)
    write_table(data, MAGIC, table, pages)
    print("xbe_demand_table: %d KB of the game's zeroed data in %d ranges, of %d KB" %
          (sum(b - a for a, b in pages) // 1024, len(pages), (end - begin) // 1024))
    mark = next((s[0] for s in section_symbols(map_path, ".text", "_xbox_cold_table")[2:3] if False), None)
    begin, end, inside, table = section_symbols(map_path, ".bss", "_xbox_cold_table")
    if table is not None:
        cold = pages_of(inside, end, lambda s: s[2] in game and cold_name(s[1]), 1, COLD_RANGES)
        # (inside the zeroed data's ranges, whose pages the program watches)
        cold = [c for c in cold if any(a <= c[0] and c[1] <= b for a, b in pages)]
        write_table(data, COLD_MAGIC, table, cold)
        print("xbe_demand_table: %d KB of cold data in %d ranges" % (sum(b - a for a, b in cold) // 1024, len(cold)))
    if len(sys.argv) > 4:
        # (after the file's '# start' line: functions seen to run only while the program or a map starts, kept together
        # and as cold as the ones never seen)
        run = set()
        for line in open(sys.argv[4]):
            if line.startswith("# start"):
                break
            if line.strip():
                run.add(line.strip())
        begin, end, inside, table = section_symbols(map_path, ".text", "_xbox_code_table")
        if table is None:
            sys.exit("xbe_demand_table: no xbox_code_table in the map")
        # (two names at one address: run if either is)
        at_address = {}
        for s in inside:
            at_address.setdefault(s[0], []).append(s)
        # (the order file has C names with and without the leading underscore)
        ran = {a for a, group in at_address.items() if any(s[1] in run or (s[1][:1] == "_" and s[1][1:] in run) for s in group)}
        cold = lambda s: s[0] not in ran and all(x[2] in game for x in at_address[s[0]])
        pages = pages_of(inside, end, cold, 2, CODE_RANGES)
        write_table(data, CODE_MAGIC, table, pages)
        print("xbe_demand_table: %d KB of code that no game has run in %d ranges, of %d KB" %
              (sum(b - a for a, b in pages) // 1024, len(pages), (end - begin) // 1024))
    open(exe, "wb").write(data)


main()
