#!/usr/bin/env python3
"""Halves the base textures whose alpha no draw needs: DXT5 becomes DXT1, of the same colours.

    h3x_masks.py <converted.map> <out.map> [--floor N] [--salt-file FILE] [--level N] [--report FILE]
    h3x_masks.py <converted.map> --list [--floor N]

Most of a campaign level's base textures are DXT5 only because the material takes its specular mask from their alpha:
Halo 3's bumps and cube maps read it, this renderer a faint even sheen (render_mesh.cpp port_xbox_material_look). A
texture whose alpha is the sheen's mask alone (h3x_policy.alpha_masked) or nobody's (alpha_unused) can do with the
eight bytes a block its colours are in: 3 to 5 MB of a level's largest area. The program sees a DXT1 base map where the
material asks for a mask and lays the sheen on evenly at about a third (xr_mesh.c sheen_unmasked, the masks' mean).

--floor N keeps the masks that go below N somewhere (0, as given by default: none is kept).

The colours are the DXT5 blocks' own, bit for bit (h3x_native.dxt_to_dxt1); only the pages those textures are in are
written anew (h3x_plants.py rebuild_pages), and the zone sets' sizes follow (h3x_resources.py write_map).
"""

import argparse
import os
import struct
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.environ.get("H3X_TOOLS") or HERE)
import h3x_hash  # noqa: E402
import h3x_native  # noqa: E402
import h3x_plants  # noqa: E402
import h3x_policy  # noqa: E402
import h3x_resources as R  # noqa: E402
import h3x_textures  # noqa: E402
from h3x_map import MapError, MapFile  # noqa: E402

DXT5 = h3x_native.format_word("DXT5")


def alpha_lowest(rows):
    """The lowest alpha of any block of these DXT5 blocks (its two ends, and 0 where it can be coded)."""
    low = 255
    for o in range(0, len(rows), 16):
        a, b = rows[o], rows[o + 1]
        if a <= b and any((int.from_bytes(rows[o + 2:o + 8], "little") >> (3 * i)) & 7 == 6 for i in range(16)):
            return 0
        low = min(low, a, b)
    return low


def wanted(m, path):
    """{resource index: the texture} of the DXT5 textures whose every user is content without their alpha."""
    textures = h3x_textures.collect(m, False)
    users = {t.tag: t.users for t in textures}
    free = h3x_policy.alpha_unused(path, users) | h3x_policy.alpha_masked(path, users)
    by_resource = defaultdict(list)
    for t in textures:
        by_resource[t.resource].append(t)
    return {r: group[0] for r, group in by_resource.items()
            if len(group) == 1 and group[0].tag in free and group[0].type == 0 and group[0].pair_index is None and
            group[0].depth == 1 and struct.unpack_from(">I", m.tags, group[0].format_at + 8)[0] == DXT5}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("output", nargs="?")
    parser.add_argument("--floor", type=int, default=0)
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
    chosen = wanted(m, options.input)
    salt = h3x_hash.find_salt(None, None, options.salt_file, near=(os.path.dirname(os.path.abspath(options.input)),))
    parts, _ = R.collect_parts(m)
    R.assign_classes(m, parts, options)
    pages = R.keep_pages(m, parts, R.Sources(m, os.path.dirname(os.path.abspath(options.input)), salt), lambda text: None)
    places, segments = defaultdict(list), defaultdict(list)
    for p in parts:
        places[(p.new_page, p.new_offset, p.length)].append(p)
        segments[p.segment].append(p)
    changed, patches, why = {}, [], Counter()
    done, saved = set(), 0
    for resource, t in sorted(chosen.items()):
        if resource in done:
            continue
        mine = [p for p in parts if p.resource == resource]
        if len(mine) != 1 or mine[0].tier != 0 or t.secondary_size or not 0 <= mine[0].length - t.primary_size < 4096:
            why["not one part"] += 1
            continue
        group = places[(mine[0].new_page, mine[0].new_offset, mine[0].length)]
        if any(p.resource not in chosen or p.tier != 0 for p in group) or \
                any(q.resource not in chosen for p in group for q in segments[p.segment]):
            why["its bytes are another's too, which reads the alpha"] += 1
            continue
        page = pages[mine[0].new_page]
        rows = page.data[mine[0].new_offset:mine[0].new_offset + t.primary_size]
        blocks = sum(max(1, (t.width >> k) + 3 >> 2) * max(1, (t.height >> k) + 3 >> 2) for k in range(t.levels))
        if blocks * 16 != len(rows):
            why["not its levels' blocks alone"] += 1
            continue
        if options.floor and alpha_lowest(rows) < options.floor:
            why["a mask that is kept"] += 1
            continue
        data = h3x_native.dxt_to_dxt1(rows)
        for p in group:
            u = chosen[p.resource]
            changed[(p.segment, 0)] = data
            patches += [(u.control_at, struct.pack(">i", len(data))),
                        (u.format_at + 8, struct.pack(">I", h3x_native.format_word("DXT1")))]
            done.add(p.resource)
        saved += len(rows) - len(data)
    log(f"{name}: {len(done)} of {len(chosen)} base textures whose alpha only the sheen (or nothing) reads become DXT1, "
        f"{saved / 1048576:.2f} MB less" + "".join(f"; {n}: {k}" for k, n in why.items()))
    if not options.output:
        return 0
    written = h3x_plants.rebuild_pages(parts, pages, changed, salt, options.level)
    file_size, _ = R.write_map(m, parts, pages, options, lambda text: None, patches)
    log(f"  {written} pages rewritten; file {m.size} -> {file_size} bytes")
    if options.report:
        with open(options.report, "w", newline="\n") as out:
            out.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (MapError, h3x_hash.HashError) as error:
        sys.exit(f"h3x_masks: {error}")
