#!/usr/bin/env python3
"""The palettes of the particles' materials, as the console looks its colours up in them (port/xbox/render/PARTICLES.md).

About half of a level's particles (blood, fire, plasma, explosions, muzzle flashes) are "palettized": their base map
holds no colours but places, 0 to 255, in a palette, a small texture the Xbox 360's pixel shader reads next:
palette(place across, the particle's palette animation down), filtered both ways. The console's pixel shader cannot
read one texture where another says; its texture units can, for a texture of 8 bits a texel and a palette of exactly
256 colours of 32 bits each. So each palette is written as that: 256 colours a row, colour i what the Xbox 360 reads at
i / 255 across, the rows one after another; the renderer takes one row for a particle (the nearest).

A palette comes in any format and width (256 or 64 across, a few 1). Its rows are its height, ROWS at most: a palette
of eight takes the room of the DXT5 that 32 rows were. Its texture says 256 by its rows, though its texels lie in
rows, not in the NV2A's own order for a texture of those sides: it is drawn only through a base map. Colours that are
linear light (bitmap curve 3) go to the display's terms, in which the renderer works (h3x_display.py). A palette of
one texel stays as it is: one colour, whatever the place.

Trails and beams ('cntl', 'beam': port/xbox/render/xr_trails.h) have palettized materials of the same kind.
"""

import struct

import h3x_display
import h3x_native

PLACES = 256
ROWS = 8
PALETTIZED = (2, 3, 5)      # a particle material's albedo options: palettized; plus billboard alpha; plus sprite alpha
# the materials that read palettes: the block of the tag's that each element of has one (None: the tag itself), the
# material's place in it, and the albedo options that are palettized (a trail's and a beam's: palettized; plus alpha)
MATERIALS = {"prt3": (None, 0x3C, PALETTIZED), "cntl": (0x26C, 0x130, (1, 2)), "beam": (0x208, 0x04, (1, 2))}


def materials(m):
    """Each such material: where it lies in the tags, and its palettized albedo options."""
    for tag, group in m.tag_groups.items():
        if group not in MATERIALS:
            continue
        size, place, options = MATERIALS[group]
        if size is None:
            yield m.at(m.tag_addresses[tag], 0x74) + place, options
            continue
        elements = m.block(m.at(m.tag_addresses[tag]), size)
        for index in range(elements.count):
            yield elements.offset(index) + place, options


def find(m, textures):
    """The textures read as palettes, by resource: those of a palettized material's second entry (the first is its
    base map) that nothing else reads, by a tag's reference or as another entry."""
    import h3x_textures
    by_image = {(t.tag, t.image): t for t in textures}
    palettes, others = set(), set()
    for o, palettized in materials(m):
        given, post = m.block(o + 0x10, 2), m.block(o + 0x28, 0x84)
        if not post.count:
            continue
        option = m.s16(given.offset(0)) if given.count else 0
        entries = m.block(post.at + 0x10, 0x18)
        for index in range(entries.count):
            at = entries.offset(index)
            key = (m.u32(at + 12) & 0xFFFF, struct.unpack_from(">H", m.tags, at + 0x10)[0])
            (palettes if index == 1 and option in palettized else others).add(key)
    readers = {}
    for tag, targets in h3x_textures.tag_references(m).items():
        if m.tag_groups.get(tag) not in (*MATERIALS, "zone", "play"):
            for target in targets:
                readers.setdefault(target, tag)
    out = {}
    for key in palettes - others:
        t = by_image.get(key)
        if t is not None and key[0] not in readers and t.pair_index is None and t.type == 0 and t.width * t.height > 1 \
                and h3x_native.channels(t.d3d_format) is not None:
            out[t.resource] = t
    return out


def rows_of(width, height, planes, linear=False):
    """The palette's bytes and its rows, from its texels (red, green, blue, alpha planes of 0 to 255)."""
    rows = 1
    while rows * 2 <= min(height, ROWS):
        rows *= 2
    if linear:
        planes = h3x_display.planes(planes)
    out = bytearray()

    def between(place, size):       # the two texels a place (in texels) lies between, and how far on
        place = min(max(place - 0.5, 0.0), size - 1.0)
        first = int(place)
        return first, min(first + 1, size - 1), place - first

    for row in range(rows):
        y0, y1, down = between((row + 0.5) / rows * height, height)
        for i in range(PLACES):
            x0, x1, across = between(i / (PLACES - 1.0) * width, width)
            texel = []
            for plane in planes:
                top = plane[y0 * width + x0] * (1 - across) + plane[y0 * width + x1] * across
                foot = plane[y1 * width + x0] * (1 - across) + plane[y1 * width + x1] * across
                texel.append(int(top * (1 - down) + foot * down + 0.5))
            red, green, blue, alpha = texel
            out += bytes((blue, green, red, alpha))
    return bytes(out), rows


def make(m, t, parts):
    """(data, width, rows, format word) of a palette, from its retail parts."""
    import h3x_terrain
    width, height, planes = h3x_terrain.Reader(t, parts).level(0)
    linear = h3x_display.curve_of(m, t) == 3 and not getattr(t, "to_display", False)
    data, rows = rows_of(width, height, planes, linear)
    return data, PLACES, rows, h3x_native.format_word("A8R8G8B8")


if __name__ == "__main__":
    ramp = list(range(0, 256, 4))       # 64 across: grey, its alpha the other way
    data, rows = rows_of(64, 1, [ramp, ramp, ramp, ramp[::-1]])
    assert rows == 1 and len(data) == 1024
    assert data[:4] == bytes((0, 0, 0, 252)) and data[-4:] == bytes((252, 252, 252, 0))
    assert all(0 <= data[4 * i + 4] - data[4 * i] <= 2 for i in range(255))
    # 256 across: every place its own texel or beside it; 32 rows: eight, each the middle of four; linear light: brighter
    wide = [[(x + y) & 255 if x + y < 256 else 255 for y in range(32) for x in range(256)]] * 4
    data, rows = rows_of(256, 32, wide)
    assert rows == ROWS and len(data) == 1024 * ROWS and abs(data[4 * 100] - 101.5) <= 1 and abs(data[1024 * 7 + 400] - 129.5) <= 1
    assert rows_of(1, 1, [[55], [55], [55], [55]], True)[0][:4] == bytes((h3x_display.TABLE[55],) * 3 + (55,))
    print("h3x_particles: ok")
