#!/usr/bin/env python3
"""The sun on a ground's relief, worked into its pictures (for h3x_resources.py, build 98).

The original lights every layer of a terrain material ('rmtr') through its relief map (bump_map_m_N): blades of grass
and clods of earth have a lit and a shaded side. The console draws no relief map on the level, so the ground's pictures
came out flat, as if nothing lit them. Where a layer's relief map repeats exactly as one of its pictures does
(base_map_m_N or detail_map_m_N: the same scale), a texel of the picture always lies under the same texel of the relief,
and on a ground that is one planar map the sun always falls on it from the same side: that light can be in the picture.

    --terrain-relief=[GLOB=]U,V,UP[,STRENGTH]     the materials whose short names match; U, V, UP: the way to the sun
                                                  along the pictures' own axes (the level's tangent, binormal, normal)

Each texel is multiplied by  (SKY + (1 - SKY) * max(0, normal . sun) / UP), SKY being the share of the light that comes
from the whole sky, and the whole picture by one number that keeps its mean as it was: the ground's brightness does not
change. A picture kept in the display's terms takes the factor's 1/2.2 power. STRENGTH (1) steepens the relief. A picture
that two materials draw is lit once, by the first of them that has a relief map for it.
"""

import fnmatch
import struct

import h3x_cut
import h3x_native
import h3x_pixels as pixels
import h3x_textures
import h3x_xenos as xenos

SKY = 0.35


def add_arguments(parser):
    parser.add_argument("--terrain-relief", action="append", default=[], metavar="[GLOB=]U,V,UP[,STRENGTH]",
                        help="a ground's relief maps lit into its pictures, the sun along the pictures' axes (h3x_relief.py)")


def _wanted(options, short):
    for item in getattr(options, "terrain_relief", None) or ():
        glob, _, numbers = item.rpartition("=")
        if not glob or fnmatch.fnmatchcase(short.lower(), glob.lower()):
            values = [float(v) for v in numbers.split(",")]
            if len(values) not in (3, 4) or values[2] <= 0.0:
                raise ValueError("--terrain-relief=%s: three or four numbers, the third above 0" % item)
            return values if len(values) == 4 else values + [1.0]
    return None


def _normals(texture, parts, level):
    """(width, height, x, y) of a relief map's level: the two stored channels, -1 to 1."""
    layout = h3x_textures.layout_of(texture)
    part, address = layout.level_source(level, texture.split)
    w, h = max(texture.width >> level, 1), max(texture.height >> level, 1)
    code = texture.d3d_format & 63
    rows = pixels.unswap(h3x_cut.read_level(layout, level, 0, parts[part], address), xenos.endian(texture.d3d_format))
    signs = [(texture.d3d_format >> (9 + 2 * c)) & 3 for c in range(4)]
    image = pixels.decode(code, w, h, rows, signs)
    one = float((1 << image.bits) - 1)
    # xenos signs: 1 two's complement, 2 biased, 0 unsigned (a relief map's texel is then 0..1 for -1..1)
    out = []
    for c in (0, 1):
        plane = image.planes[c]
        if signs[c] == 1:
            half = (1 << image.bits) >> 1
            out.append([(v - 2 * half if v >= half else v) / float(half - 1) for v in plane])
        else:
            out.append([v / one * 2.0 - 1.0 for v in plane])
    return w, h, out[0], out[1]


def _light(x, y, sun):
    """The factor of each texel, mean 1."""
    u, v, up, strength = sun
    length = (u * u + v * v + up * up) ** 0.5
    u, v, up = u / length, v / length, up / length
    out = []
    for a, b in zip(x, y):
        a, b = a * strength, b * strength
        flat = a * a + b * b
        if flat > 0.98:
            k = (0.98 / flat) ** 0.5
            a, b, flat = a * k, b * k, 0.98
        d = a * u + b * v + (1.0 - flat) ** 0.5 * up
        out.append(SKY + (1.0 - SKY) * (d if d > 0.0 else 0.0) / up)
    mean = sum(out) / len(out)
    return [f / mean for f in out]


def prepare(m, textures, parts, retail, options, log):
    """Gives the pictures their light (texture.relief: {level: factors}); h3x_cut.build multiplies it in."""
    if not getattr(options, "terrain_relief", None):
        return
    import h3x_terrain
    by_tag = {}
    for t in textures:
        by_tag.setdefault(t.tag, {})[t.image] = t
    by_segment = {(part.segment, part.tier): part for part in parts}
    names_of = h3x_terrain.template_names(m)
    done = {}
    for tag, group in sorted(m.tag_groups.items(), key=lambda e: m.tag_names.get(e[0], "")):
        if group != "rmtr":
            continue
        short = m.tag_names.get(tag, "?").split(chr(92))[-1]
        sun = _wanted(options, short)
        post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
        if sun is None or not post.count:
            continue
        at = post.at
        entries, constants = m.block(at + 0x10, 0x18), m.block(at + 0x1C, 0x10)
        names = names_of.get(m.u32(at + 12) & 0xFFFF, [])
        found = {}
        for i in range(min(entries.count, len(names))):
            e = entries.offset(i)
            handle, constant = m.u32(e + 12), m.tags[e + 0x15]
            t = by_tag.get(handle & 0xFFFF, {}).get(struct.unpack_from(">H", m.tags, e + 0x10)[0]) if handle != 0xFFFFFFFF else None
            if t is not None and t.type == 0 and t.pair_index is None and (t.record["segment"], 0) in by_segment and constant < constants.count:
                found[names[i]] = (t, struct.unpack_from(">4f", m.tags, constants.offset(constant)))
        for layer in range(4):
            for relief_name in ("bump_map_m_%d" % layer, "detail_bump_m_%d" % layer):
                relief = found.get(relief_name)
                if relief is None or max(relief[0].width, relief[0].height) <= 4 or \
                        xenos.texture_format(relief[0].d3d_format) not in (49, 60):
                    continue
                for picture_name in ("detail_map_m_%d" % layer, "base_map_m_%d" % layer):
                    picture = found.get(picture_name)
                    if picture is None or picture[1] != relief[1] or max(picture[0].width, picture[0].height) <= 4 or \
                            h3x_native.channels(picture[0].d3d_format) is None:
                        continue
                    t, r = picture[0], relief[0]
                    if t.tag in done:
                        continue
                    ps = by_segment.get((r.record["segment"], 1))
                    data = (retail.part(by_segment[(r.record["segment"], 0)]), retail.part(ps) if ps else None)
                    t.relief = {}
                    for level in range(t.levels):
                        w, h = max(t.width >> level, 1), max(t.height >> level, 1)
                        rl = 0
                        while rl + 1 < r.levels and (r.width >> rl) > w:
                            rl += 1
                        if min(w, h) < 4 or data[h3x_textures.layout_of(r).level_source(rl, r.split)[0]] is None:
                            continue
                        rw, rh, x, y = _normals(r, data, rl)
                        factors = _light(x, y, sun)
                        if (rw, rh) != (w, h):
                            factors = [factors[(j * rh // h) * rw + i * rw // w] for j in range(h) for i in range(w)]
                        t.relief[level] = factors
                    done[t.tag] = True
                    top = t.relief.get(min(t.relief)) if t.relief else None
                    if top:
                        some = sorted(top[::7])
                        log(f"--terrain-relief {short}: {t.tag_name.split(chr(92))[-1]} lit through {r.tag_name.split(chr(92))[-1]} "
                            f"(x{relief[1][0]:g},{relief[1][1]:g}): its texels times {some[len(some) // 20]:.2f} to "
                            f"{some[len(some) - 1 - len(some) // 20]:.2f} (5th and 95th percentile), mean 1")


def lit(t, level, blocks):
    """A retail level's stored blocks with the light in them."""
    factors = (getattr(t, "relief", None) or {}).get(level)
    if factors is None:
        return blocks
    code = h3x_native.SAME.get(t.d3d_format & 63, t.d3d_format & 63)
    endian = xenos.endian(t.d3d_format)
    w, h = max(t.width >> level, 1), max(t.height >> level, 1)
    image = pixels.decode(code, w, h, pixels.unswap(blocks, endian))
    top = (1 << image.bits) - 1
    if not getattr(t, "to_display", False):     # (stored in the display's terms already)
        factors = [f ** (1.0 / 2.2) for f in factors]
    # the stored channels that are colour: every one the red, green and blue of the picture come from
    colours = {c for c in h3x_native.channels(t.d3d_format)[:3] if c <= 3}
    planes = [[min(top, int(v * f + 0.5)) for v, f in zip(plane, factors)] if c in colours else plane
              for c, plane in enumerate(image.planes)]
    return pixels.unswap(pixels.encode(code, pixels.Image(w, h, planes, image.bits)), endian)
