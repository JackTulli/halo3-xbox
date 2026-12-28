#!/usr/bin/env python3
"""Gives a converted map the HUD's round counters back: the picture with a number in every round.

    h3x_meters.py <converted.map> <retail.map> <out.map> [--maps-dir DIR] [--salt-file FILE] [--report FILE]
    h3x_meters.py <converted.map> <retail.map> --list

Halo 3 draws the grids of small rounds under a weapon's number from one picture ('bitm' ui\\chud\\bitmaps\\
ballistic_meters, 512x256 in 32 bits): its blue says which round a dot is part of (0 up to 59, exactly), its green how
far the dot's colour goes from the grid's second colour to its first, its alpha how solid it is. The shader
(chud_meter_shader.hlsl) lights the rounds whose number is below what the gun has left. A block format (DXT5, up to
build 107) rounds those numbers off, and the console has no shader that could compare them.

So the picture becomes one of 8 bits a dot, half as large each way: every dot is an entry of a table of at most 256
different (number, green, alpha), and the program (xr_game.c xr_game_draw_counter) makes the grid's palette from the
table and the rounds left. The table lies in the picture's last four rows, which hold nothing: "H3M1", then three
bytes an entry. 32 KB in all.

Only the page the picture is in is written anew (h3x_plants.py rebuild_pages); every other one keeps its bytes.
"""

import argparse
import os
import struct
import sys
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.environ.get("H3X_TOOLS") or HERE)
import h3x_hash  # noqa: E402
import h3x_native  # noqa: E402
import h3x_pixels  # noqa: E402
import h3x_plants  # noqa: E402
import h3x_resources as R  # noqa: E402
import h3x_textures  # noqa: E402
import h3x_xenos  # noqa: E402
from h3x_map import MapError, MapFile  # noqa: E402

NAME = "ui\\chud\\bitmaps\\ballistic_meters"
SIGNATURE = b"H3M1"
ROWS = 4
LIMIT = 256


def picture_of(m):
    found = [t for t in h3x_textures.collect(m, False) if t.tag_name == NAME]
    return found[0] if found else None


def retail_picture(m, directory):
    """The retail picture's largest level: (width, height, bytes, four a dot: blue, green, red, alpha)."""
    t = picture_of(m)
    if t is None:
        raise MapError("the retail map has no round counters' picture")
    parts, _ = R.collect_parts(m)
    by_place = {(p.resource, p.tier): p for p in parts}
    layout = h3x_xenos.Layout(t.d3d_format, t.type, t.width, t.height, t.depth, t.levels)
    if layout.bytes != 4:
        raise MapError("the retail picture of the round counters is of another format")
    tier, base = layout.level_source(0, t.split)
    data = R.Retail(m, R.Sources(m, directory, None)).part(by_place[(t.resource, tier)])
    level = layout.levels[0]
    rows = bytearray(t.width * t.height * 4)
    for y in range(level.blocks_y):
        for x in range(level.blocks_x):
            o, q = base + layout.block_offset(0, 0, x, y), (y * level.blocks_x + x) * 4
            rows[q:q + 4] = data[o:o + 4]
    return t.width, t.height, h3x_pixels.unswap(bytes(rows), h3x_xenos.endian(t.d3d_format))


def halve(width, height, rows):
    """Half the size each way: [(number, green, alpha)] in reading order. A dot is part of the round most of its four
    are part of (never a mean of two rounds' numbers); its alpha is the four's mean."""
    out = []
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            four = [rows[o:o + 4] for o in ((y * width + x) * 4, (y * width + x + 1) * 4,
                                           ((y + 1) * width + x) * 4, ((y + 1) * width + x + 1) * 4)]
            weight = defaultdict(int)
            for blue, green, _, alpha in four:
                weight[blue] += alpha
            total = sum(weight.values())
            if not total:
                out.append((0, 0, 0))
                continue
            number = max(weight, key=lambda n: (weight[n], -n))
            members = [f for f in four if f[0] == number and f[3]]
            green = sum(f[1] * f[3] for f in members) / sum(f[3] for f in members)
            out.append((number, int(green + 0.5), (total + 2) // 4))
    return out


def entries_of(dots):
    """(the table, each dot's entry, the steps of alpha): the most steps that fit in 256 entries. The picture's greens
    are 0 to 5 of 255, which the shader's mix of two colours cannot show: they count as 0."""
    if max((g for _, g, a in dots if a), default=0) <= 8:
        dots = [(n, 0, a) for n, _, a in dots]
    for steps in (32, 24, 16, 12, 8, 6, 5, 4, 3, 2):
        level = lambda v, steps=steps: int(v * steps / 255.0 + 0.5) * 255 // steps     # noqa: E731
        classes = {(n, g, level(a)) for n, g, a in dots if level(a)}
        if len(classes) < LIMIT:
            table = [(0, 0, 0)] + sorted(classes)
            index = {c: i for i, c in enumerate(table)}
            return table, [index.get((n, g, level(a)), 0) for n, g, a in dots], steps
    raise MapError("the round counters' picture has too many different dots for a table of 256")


def empty_entries(width, height, table, dots):
    """The entries of alpha 0 beside a round: with that round's number and green, so that the filter blends its edge
    to nothing in its own colour and not to black. As many as the table has room for."""
    index = {c: i for i, c in enumerate(table)}
    out = list(dots)
    for y in range(height):
        for x in range(width):
            if dots[y * width + x]:
                continue
            for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, 1), (-1, 1), (1, -1)):
                if 0 <= x + dx < width and 0 <= y + dy < height:
                    beside = dots[(y + dy) * width + x + dx]
                    if beside:
                        key = (table[beside][0], table[beside][1], 0)
                        if key not in index and len(table) < LIMIT:
                            index[key] = len(table)
                            table.append(key)
                        if key in index:
                            out[y * width + x] = index[key]
                            break
    return out


def build(m, directory):
    """(width, height, the picture's bytes as the console reads them, a line about it) from the retail map."""
    width, height, rows = retail_picture(m, directory)
    dots = halve(width, height, rows)
    width, height = width // 2, height // 2
    if any(dots[k][2] for k in range((height - ROWS) * width, height * width)) or ROWS * width < 4 + 3 * LIMIT:
        raise MapError("the round counters' picture has no room for its table")
    table, picture, steps = entries_of(dots)
    count = len(table)
    picture = empty_entries(width, height, table, picture)
    body = bytearray(picture)
    text = SIGNATURE + b"".join(bytes(e) for e in table)
    at = (height - ROWS) * width
    body[at:] = text + bytes(ROWS * width - len(text))
    data = h3x_native.lay_out_level("L8", width, height, bytes(body), False)
    return width, height, data, (f"{width}x{height}, {max(e[0] for e in table) + 1} rounds, {count} kinds of dot "
                                 f"({steps} steps of alpha) and {len(table) - count} empty ones")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("retail")
    parser.add_argument("output", nargs="?")
    parser.add_argument("--maps-dir", help="where the retail shared maps are (else beside the retail map)")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--salt-file", help="the 34 bytes the page checksums start from")
    parser.add_argument("--level", type=int, default=9)
    parser.add_argument("--report")
    options = parser.parse_args()
    if not options.output and not options.list:
        parser.error("an output, or --list")
    options.keep_pages = True
    lines = []

    def log(text):
        lines.append(text)
        print(text, flush=True)

    m = MapFile(options.input)
    name = os.path.basename(options.input)
    t = picture_of(m)
    if t is None:
        raise MapError(f"{name} has no round counters' picture")
    width, height, data, about = build(MapFile(options.retail),
                                       options.maps_dir or os.path.dirname(os.path.abspath(options.retail)))
    log(f"{name}: the round counters' picture, {t.describe()}, becomes {about}")
    if not options.output:
        return 0
    if t.pair_index is not None:
        raise MapError(f"{name}: the round counters' picture shares its data with another")
    salt = h3x_hash.find_salt(None, None, options.salt_file, near=(os.path.dirname(os.path.abspath(options.input)),))
    parts, _ = R.collect_parts(m)
    R.assign_classes(m, parts, options)
    pages = R.keep_pages(m, parts, R.Sources(m, os.path.dirname(os.path.abspath(options.input)), salt), lambda text: None)
    mine = [p for p in parts if p.resource == t.resource]
    if len(mine) != 1 or mine[0].tier != 0:
        raise MapError(f"{name}: the round counters' picture is not one part")
    old = mine[0].length
    patches = [(t.control_at, struct.pack(">i", len(data))), (t.control_at + 0x14, struct.pack(">i", 0)),
               (t.format_at, struct.pack(">hhbbbBI", width, height, 1, 1, t.type, 0, h3x_native.format_word("L8")))]
    written = h3x_plants.rebuild_pages(parts, pages, {(mine[0].segment, 0): data}, salt, options.level)
    file_size, _ = R.write_map(m, parts, pages, options, lambda text: None, patches)
    log(f"  {old} -> {len(data)} bytes; {written} pages rewritten; file {m.size} -> {file_size} bytes")
    if options.report:
        with open(options.report, "w", newline="\n") as out:
            out.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (MapError, h3x_hash.HashError) as error:
        sys.exit(f"h3x_meters: {error}")
