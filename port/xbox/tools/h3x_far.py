#!/usr/bin/env python3
"""Calms the ground's repeating pictures from afar: their smaller levels get less contrast.

    h3x_far.py <converted.map> <out.map> [--salt-file FILE] [--level N] [--report FILE]
    h3x_far.py <converted.map> --list

A tile of h3x_ground.py repeats up to 400 times over a level. From close by that does not show. On a hill across the valley
one tile covers 30 pixels, and the eye sees the same spot come back in rows (Tsavo Highway's cliffs; the grid on Sandtrap's
dunes was the same thing). What a picture should bring at that distance is its colour, which the ground's colour texture
holds, not its grain. So every level of a tile of 128 texels and less is drawn towards the tile's mean, which is one half in
every channel (h3x_ground.py HALF): 85% of its contrast is left at 128 texels, 20% at 8. Nothing changes from close by, and
the console does the same work as before.

The blocks' two end colours are moved and their texels' indices stay, so nothing is coded anew; the sizes stay the same.
"""

import argparse
import os
import struct
import sys
from collections import defaultdict

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.environ.get("H3X_TOOLS") or HERE)
import h3x_hash  # noqa: E402
import h3x_native  # noqa: E402
import h3x_plants  # noqa: E402
import h3x_resources as R  # noqa: E402
import h3x_textures  # noqa: E402
from h3x_ground import MARK  # noqa: E402
from h3x_map import MapError, MapFile  # noqa: E402

DXT1 = h3x_native.format_word("DXT1")
LEFT = {128: 0.85, 64: 0.62, 32: 0.42, 16: 0.28}      # (of the contrast, by the level's larger side; 0.2 below)


def _split(word):
    return np.stack([(word >> 11 & 31) * 255 / 31.0, (word >> 5 & 63) * 255 / 63.0, (word & 31) * 255 / 31.0], -1)


def _word(colour):
    c = np.clip(colour, 0, 255)
    return ((c[..., 0] * 31 / 255 + 0.5).astype(np.uint32) << 11 | (c[..., 1] * 63 / 255 + 0.5).astype(np.uint32) << 5 |
            (c[..., 2] * 31 / 255 + 0.5).astype(np.uint32))


def calm(rows, left):
    """DXT1 blocks (bytes) with this much of their contrast about the middle left."""
    a = np.frombuffer(rows, "<u2").reshape(-1, 4).astype(np.uint32)
    first, second, bits = a[:, 0], a[:, 1], a[:, 2] | a[:, 3] << 16
    four = first > second
    p, q = (_word(127.5 + left * (_split(w) - 127.5)) for w in (first, second))
    # the two ends' order says what the indices 2 and 3 mean: kept, the ends changed over where the rounding turned it
    turn = four & (p < q)
    p, q, bits = np.where(turn, q, p), np.where(turn, p, q), np.where(turn, bits ^ 0x55555555, bits)
    turn = ~four & (p > q)
    low = ~(bits >> 1) & 0x55555555
    p, q, bits = np.where(turn, q, p), np.where(turn, p, q), np.where(turn, bits ^ low, bits)
    bits = np.where(four & (p == q), 0, bits)
    out = np.stack([p, q, bits & 0xFFFF, bits >> 16], 1).astype("<u2")
    return out.tobytes()


def tiles(m):
    """{resource: the texture} of the tiles: what the materials marked by h3x_ground.py draw whose last level is the middle"""
    by_tag = defaultdict(dict)
    for t in h3x_textures.collect(m, False):
        by_tag[t.tag][t.image] = t
    out, users = {}, defaultdict(set)
    for tag, group in m.tag_groups.items():
        if group != "rmtr":
            continue
        post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
        if not post.count:
            continue
        entries, constants = m.block(post.at + 0x10, 0x18), m.block(post.at + 0x1C, 0x10)
        drawn, marked = [], False
        for i in range(entries.count):
            e = entries.offset(i)
            handle, constant = m.u32(e + 12), m.tags[e + 0x15]
            if handle == 0xFFFFFFFF or constant >= constants.count:
                continue
            u, v, code, w = struct.unpack_from(">4f", m.tags, constants.offset(constant))
            if (u, v, w) == (1.0, 1.0, MARK):
                marked = True
            elif (code, w) == (0.0, 0.0):
                t = by_tag.get(handle & 0xFFFF, {}).get(struct.unpack_from(">H", m.tags, e + 0x10)[0])
                if t is not None and t.type == 0 and t.pair_index is None and max(t.width, t.height) > 16 and \
                        struct.unpack_from(">I", m.tags, t.format_at + 8)[0] == DXT1:
                    drawn.append(t)
        if marked:
            for t in drawn:
                out[t.resource] = t
                users[t.resource].add(m.tag_names.get(tag, "?").split(chr(92))[-1])
    return out, users


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("output", nargs="?")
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
    chosen, users = tiles(m)
    salt = h3x_hash.find_salt(None, None, options.salt_file, near=(os.path.dirname(os.path.abspath(options.input)),))
    parts, _ = R.collect_parts(m)
    R.assign_classes(m, parts, options)
    pages = R.keep_pages(m, parts, R.Sources(m, os.path.dirname(os.path.abspath(options.input)), salt), lambda text: None)
    places, segments, mine = defaultdict(list), defaultdict(list), defaultdict(list)
    for p in parts:
        places[(p.new_page, p.new_offset, p.length)].append(p)
        segments[p.segment].append(p)
        mine[p.resource].append(p)
    changed, calmed = {}, 0
    for resource, t in sorted(chosen.items()):
        p = mine[resource][0] if len(mine[resource]) == 1 else None
        if p is None or p.tier != 0 or t.secondary_size or t.primary_size > p.length or \
                len(places[(p.new_page, p.new_offset, p.length)]) != 1 or len(segments[p.segment]) != 1:
            continue
        rows = bytes(pages[p.new_page].data[p.new_offset:p.new_offset + p.length])
        out, at = [], 0
        for k in range(t.levels):
            w, h = max(t.width >> k, 1), max(t.height >> k, 1)
            size = (w + 3 >> 2) * (h + 3 >> 2) * 8
            left = LEFT.get(max(w, h), 1.0 if max(w, h) > 128 else 0.2)
            out.append(rows[at:at + size] if left == 1.0 else calm(rows[at:at + size], left))
            at += size
        middle = _split(np.frombuffer(rows[at - 8:at - 6], "<u2").astype(np.uint32))[0]
        if at != t.primary_size or abs(middle - 127.5).max() > 14:      # (not a tile of the ground's)
            continue
        changed[(p.segment, 0)] = b"".join(out) + rows[at:]
        calmed += 1
        if options.list:
            log(f"  {t.tag_name.split(chr(92))[-1]} {t.width}x{t.height}, {t.levels} levels: {', '.join(sorted(users[resource]))}")
    log(f"{os.path.basename(options.input)}: {calmed} of the ground's tiles calmed from afar")
    if not options.output:
        return 0
    written = h3x_plants.rebuild_pages(parts, pages, changed, salt, options.level)
    file_size, _ = R.write_map(m, parts, pages, options, lambda text: None, [])
    log(f"  {written} pages rewritten; file {m.size} -> {file_size} bytes")
    if options.report:
        with open(options.report, "w", newline="\n") as out:
            out.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (MapError, h3x_hash.HashError) as error:
        sys.exit(f"h3x_far: {error}")
