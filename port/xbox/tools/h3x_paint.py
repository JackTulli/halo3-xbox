#!/usr/bin/env python3
"""Gives the surfaces that a converted map paints black, because they show only what they reflect, a colour.

    h3x_paint.py <converted.map> <out.map> [--color R,G,B]
    h3x_paint.py <converted.map> --list

A common material ('rmsh') multiplies its picture by a colour, "albedo_color". The Wraith's materials (the hull, its
torn parts, the mortar and the small turret) have black there: on the Xbox 360 all of their colour is the reflection
of the lights and of the surroundings, tinted from normal_specular_tint (seen head on) to glancing_specular_tint (from
the side). The original Xbox's renderer draws no reflection on a jointed model, so a Wraith was a black shape.

A material is taken for such a one if its colour is black, it is solid, gives no light of its own and has the
two-lobed reflection with the level's or its own mirror image (options 0, 4, 5, 6 and 7 of its render method). What is
only meant to be black (a level's "black", a plain surface) has no such reflection and stays as it is.

Twelve bytes a material change, in place, and the file's checksum with them: the map keeps its size, its pages and the
memory it needs.
"""

import argparse
import os
import shutil
import struct
import sys

sys.path.insert(0, os.environ.get("H3X_TOOLS") or os.path.dirname(os.path.abspath(__file__)))
from h3x_map import MapError, MapFile  # noqa: E402

# (in linear light, as the constant is: the program takes it to the display's terms)
COLOR = (0.43, 0.55, 0.83)
CHECKSUM = 0x2C4            # in the header


def black_mirrors(m):
    """[(material's tag, where its colour is in the tags)] of the black materials that only reflect."""
    found = []
    for tag, group in sorted(m.tag_groups.items()):
        if group != "rmsh":
            continue
        at = m.at(m.tag_addresses[tag], 0x34)
        options, post = m.block(at + 0x10, 2), m.block(at + 0x28, 0x84)
        if options.count < 8 or not post.count:
            continue
        option = [m.s16(options.offset(k)) for k in range(8)]
        if option[0] not in (0, 1, 2) or option[4] != 2 or option[5] not in (1, 2) or option[6] or option[7]:
            continue
        place, constants = m.s16(post.offset(0) + 0x74 + 8), m.block(post.offset(0) + 0x1C, 0x10)
        if 0 <= place < constants.count:
            color = constants.offset(place)
            if max(struct.unpack_from(">3f", m.tags, color)) < 0.02:
                found.append((tag, color))
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("map")
    parser.add_argument("out", nargs="?")
    parser.add_argument("--color", help="red, green and blue, 0 to 1 in linear light")
    parser.add_argument("--list", action="store_true")
    options = parser.parse_args()
    m = MapFile(options.map)
    found = black_mirrors(m)
    name = os.path.basename(options.map)
    print(f"{name}: {len(found)} black materials that only reflect" + "".join(f"\n  {m.tag_names.get(t, t)}" for t, _ in found))
    if options.list:
        return 0
    if not options.out:
        parser.error("no file to write")
    color = tuple(float(v) for v in options.color.split(",")) if options.color else COLOR
    if len(color) != 3 or not all(0.0 <= v <= 1.0 for v in color):
        parser.error("--color takes three numbers from 0 to 1")
    shutil.copyfile(options.map, options.out)
    start = m.tags_offset + m.deltas[2]
    new = struct.pack(">3f", *color)
    with open(options.out, "r+b") as out:
        # the header's cached_map_checksum is the exclusive or of all the words after the header (h3x_resources.py
        # write_map): what a changed word was and what it is go into it
        out.seek(CHECKSUM)
        checksum = struct.unpack(">I", out.read(4))[0]
        for _, at in found:
            out.seek(start + at)
            old = out.read(12)
            if old != bytes(m.tags[at:at + 12]) or (start + at) % 4:
                raise MapError(f"{name}: the tags are not where they should be in the file")
            for word in struct.unpack(">3I", old) + struct.unpack(">3I", new):
                checksum ^= word
            out.seek(start + at)
            out.write(new)
        out.seek(CHECKSUM)
        out.write(struct.pack(">I", checksum))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except MapError as error:
        sys.exit(f"h3x_paint: {error}")
