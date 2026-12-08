#!/usr/bin/env python3
"""Stage 2L of h3x_resources.py: a level's lightmap baked into one plain 2D colour texture the
console's renderer multiplies the base map by.

What the game has ('sLdT' -> per BSP s_scenario_lightmap_bsp_data, 0x1b4 bytes): nine scales
(+8, 0x18 each: only the first float of each is used), coefficients_bitmap (+0xe0) and
dominant_light_bitmap (+0xf0). The coefficients bitmap is an array of 8 layers of DXT5: four
spherical-harmonic coefficients a colour channel, each in two layers (a, b):

    coefficient i = ((a.rgb + b.rgb - 0.5) * 2 - 1) * scale[i] * a.alpha * b.alpha

(tu/blamlibxbox/geometry_sampling.cpp geometry_sampling_decode_lightprobe: the game's own decode
on the processor; the Xbox 360's shader does the same). Coefficient 0 (layers 0 and 1) is the
constant term: the light a surface gets from all directions.

What is written in its place, for every image of the coefficients bitmap: a 2D texture of

    t = min(1, k * coefficient0 / 4)        a colour channel, negative values 0,
    texel = t ^ (1 / gamma)                 gamma 2.2 (--lightmap-gamma; 1: t itself)

  - k is chosen for the map so that the brightest 1% of the lit texels reach t = 1 (they clip).
    It is written into the map as coefficients_map_scale[0] = 4 / k, so that coefficient0 =
    t * scale[0]: the console's renderer scales per-vertex lighting and probes by the same k.
    Valhalla's lightmap is not spread wide: a sunlit texel is t = 0.75 to 0.85 (0.88 to 0.92 as
    a texel), a shadow 0.1 to 0.3. So the texture is nearly the display's light as it stands,
    and the factor that makes the 90th percentile of the lit texels exactly 1 is written as
    coefficients_map_scale[1] (1.085 for Valhalla): base * texel * scale[1], not * 4.
  - gamma: the base maps the renderer multiplies it with are stored gamma-encoded, and so is
    the picture it draws; a product of two encoded values is the encoded product of the two
    lights, so the light must be encoded the same way. It also gives the shadows most of the
    code values, which a 5:6:5 texture needs. For a vertex or a probe the same light is
    min(1, k * coefficient0 / 4) ^ (1 / gamma) * scale[1].
  - texels of the lightmap no surface uses (both alphas 0) take no part in the reduction and
    are filled from their neighbours afterwards, so that filtering at the edge of a chart does
    not pull in black.
  - size: the retail side halved until it is at most --lightmap-side (256); format DXT1 with
    all its levels, or R5G6B5 (--lightmap-format), in the console's layout (h3x_native.py) so
    the renderer draws it where it lies; with --layout xbox360 it is not baked.
  - a picture of level 0 is written beside the map: <map>.lightmap<N>.png.

The bitmap's image becomes 2D: its bitmap_data depth is 1 and its type 0, and so is the
resource's description. What in the game still looks at it: render_method_submit.cpp
(_render_method_extern_texture_lightprobe_texture) binds image 0 and, depth not being 8, turns
the packed-lightmap shader switch off: no harm. geometry_sampling_sample_lightprobe_bitmaps
(the processor's sampler, for the light on objects standing on the level) decodes only depth 8
or 4: with depth 1 it reads nothing and returns zero coefficients, so objects get no light from
the level's lightmap until that sampler learns this texture. scenario_structure_bsp_has_valid_
lightmap_geometry wants only the two references set.

The dominant light bitmap (2 layers of DXT5: a direction's colour in the same packing, scale[4];
read by the same two places) becomes the smallest thing they accept: one 4x4 DXT5 block, 2D,
black, in the Xbox 360's layout (the processor's sampler reads depth 1 as plain alpha, blue,
green).
"""

import os
import struct
import zlib

import h3x_cut
import h3x_native
import h3x_pixels as pixels
import h3x_textures
import h3x_xenos as xenos
from h3x_map import MapError


def add_arguments(parser):
    parser.add_argument("--lightmap-side", type=int, default=256,
                        help="stage 2L: the most a side of the baked lightmap texture has (default 256; 0: no bake)")
    parser.add_argument("--lightmap-format", choices=("dxt1", "r5g6b5"), default="dxt1")
    parser.add_argument("--lightmap-gamma", type=float, default=2.2,
                        help="the baked light is stored as value ^ (1 / gamma) (default 2.2; 1: as it is)")
    parser.add_argument("--lightmap-exposure", choices=("percentile", "camera"), default="percentile",
                        help="how k is chosen: percentile (the brightest 1%% of the lit texels clip) or camera (as the "
                             "Xbox 360's auto exposure: the scenario's camera fx adjustment, minimum and maximum, "
                             "against a reference map)")
    parser.add_argument("--lightmap-exposure-measure", choices=("log", "median", "mean"), default="log",
                        help="camera: the lit texels' measure the exposure follows (default log: log-average)")
    parser.add_argument("--lightmap-exposure-reference", default="2.6389,-4.8365,0.4378",
                        help="camera: K,ADJUSTMENT,G of the reference map (default Valhalla's: its percentile k, "
                             "its camera fx adjustment and the log-average of its lit texels' max(r, g, b) at 1024)")
    parser.add_argument("--lightmap-exposure-base", type=float, default=1.5,
                        help="camera: k at 0 stops; sets where the reference lies between its camera fx's minimum "
                             "and maximum (default 1.5: Valhalla at 0.8 stops, fitted to Xbox 360 screenshots)")
    parser.add_argument("--lightmap-k-scale", type=float, default=1.0,
                        help="multiplies the chosen k (default 1)")


def write_png(path, width, height, rows):
    """rows: bytes, 3 a pixel."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + rows[y * width * 3:(y + 1) * width * 3] for y in range(height))
    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                  chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def constant_term(a, b, scale):
    """Layers 0 and 1 (h3x_pixels images, DXT5) -> three planes of coefficient 0 and a plane of cover (0 or 1)."""
    out = []
    alpha = [x * y for x, y in zip(a.planes[3], b.planes[3])]
    factor = scale / (255.0 * 255.0)
    for c in range(3):
        out.append([max(0.0, ((x + y) * (2.0 / 255.0) - 2.0) * w * factor) for x, y, w in zip(a.planes[c], b.planes[c], alpha)])
    return out, [1 if w else 0 for w in alpha]


def reduce(planes, cover, width, height, shift):
    """Each 2^shift square of texels becomes one: the mean of those a surface uses."""
    step = 1 << shift
    w, h = width >> shift, height >> shift
    new_cover = [0] * (w * h)
    sums = [[0.0] * (w * h) for _ in planes]
    for y in range(height):
        row = y * width
        target = (y >> shift) * w
        for x0 in range(w):
            base = row + x0 * step
            n = sum(cover[base:base + step])
            if n:
                new_cover[target + x0] += n
                for c, plane in enumerate(planes):
                    # (an unused texel's value is 0: its alphas are)
                    sums[c][target + x0] += sum(plane[base:base + step])
    out = [[s / n if n else 0.0 for s, n in zip(plane, new_cover)] for plane in sums]
    return out, [1 if n else 0 for n in new_cover], w, h


def fill(planes, cover, width, height, passes=4):
    """Texels no surface uses take the mean of their used neighbours, a ring at a time."""
    for _ in range(passes):
        grown = list(cover)
        new = [list(p) for p in planes]
        for y in range(height):
            for x in range(width):
                i = y * width + x
                if cover[i]:
                    continue
                near = [j for j in ((i - 1) if x else -1, (i + 1) if x + 1 < width else -1,
                                    (i - width) if y else -1, (i + width) if y + 1 < height else -1) if j >= 0 and cover[j]]
                if near:
                    for c, plane in enumerate(planes):
                        new[c][i] = sum(plane[j] for j in near) / len(near)
                    grown[i] = 1
        planes, cover = new, grown
    return planes


def halve_light(planes, width, height):
    w, h = max(width >> 1, 1), max(height >> 1, 1)
    out = []
    for plane in planes:
        new = []
        for y in range(h):
            r0 = plane[min(2 * y, height - 1) * width:][:width]
            r1 = plane[min(2 * y + 1, height - 1) * width:][:width]
            for x in range(w):
                x0, x1 = min(2 * x, width - 1), min(2 * x + 1, width - 1)
                new.append((r0[x0] + r0[x1] + r1[x0] + r1[x1]) * 0.25)
        out.append(new)
    return out, w, h


def scenario_camera_fx(m):
    """The scenario's camera fx exposure: (flags, value, minimum, maximum, adjustment), or None."""
    for tag, group in m.tag_groups.items():
        if group != "scnr":
            continue
        reference = m.u32(m.at(m.tag_addresses[tag]) + 0x6B0 + 12)
        if reference == 0xFFFFFFFF or (reference & 0xFFFF) not in m.tag_addresses:
            return None
        o = m.at(m.tag_addresses[reference & 0xFFFF], 0xE4)
        value, _, _, minimum, maximum, adjustment = struct.unpack_from(">6f", m.tags, o + 4)
        return m.u16(o), value, minimum, maximum, adjustment
    return None


def lightmap_exposure_k(values, k_percentile, exposure, options, log):
    """camera mode: k from the scenario's camera fx (h3x_lightmap's 01_lightmap_exposure patch)."""
    if options.lightmap_exposure != "camera" or not values:
        return k_percentile
    if exposure is None:
        log("   exposure: the scenario has no camera fx: k stays the percentile's")
        return k_percentile
    import math
    flags, value, minimum, maximum, adjustment = exposure
    ref_k, ref_adjustment, ref_g = (float(x) for x in options.lightmap_exposure_reference.split(","))
    base = options.lightmap_exposure_base
    floor = values[min(len(values) - 1, int(len(values) * 0.99))] / 1000.0
    measures = {"median": values[len(values) // 2], "mean": sum(values) / len(values),
                "log": 2.0 ** (sum(math.log2(max(v, floor, 1e-9)) for v in values) / len(values))}
    g = measures[options.lightmap_exposure_measure]
    if flags & 4:
        free = math.log2(ref_k / base) + (adjustment - ref_adjustment) - math.log2(max(g, 1e-9) / ref_g)
        stops = min(max(free, minimum), maximum)
        how = (f"auto: log2({ref_k:g} / {base:g}) + ({adjustment:.3f} - {ref_adjustment:.3f}) - log2({g:.4f} / {ref_g:g}) = "
               f"{free:.3f} stops, clamped to [{minimum:g}, {maximum:g}]: {stops:.3f}")
    else:
        stops = min(max(value, minimum), maximum)
        how = f"fixed exposure {value:g}, clamped to [{minimum:g}, {maximum:g}]: {stops:.3f}"
    k = base * 2.0 ** stops
    log(f"   exposure (camera fx flags {flags:#x}): measures median {measures['median']:.4f} mean {measures['mean']:.4f} "
        f"log-average {measures['log']:.4f} ({options.lightmap_exposure_measure}); {how}; k = {base:g} * 2^{stops:.3f} = "
        f"{k:.4f} ({k / k_percentile:.2f} x the percentile's {k_percentile:.4f})")
    return k


def bake_image(texture, primary, scale, options, log, label, exposure=None):
    """One image of a coefficients bitmap -> (the texture's bytes in the console's layout, width, height, levels,
    format word, k, the picture's rows)."""
    t = texture
    code = xenos.texture_format(t.d3d_format)
    if t.type != 3 or t.depth != 8 or code not in (20, 53) or t.split:
        raise MapError(f"{t.tag_name}: not a lightmap this tool knows ({t.describe()})")
    layout = h3x_textures.layout_of(t)
    layers = [pixels.decode(20, t.width, t.height, pixels.unswap(h3x_cut.read_level(layout, 0, layer, primary, 0),
                                                                    xenos.endian(t.d3d_format))) for layer in (0, 1)]
    planes, cover = constant_term(layers[0], layers[1], scale)
    used = sum(cover)
    shift = 0
    while max(t.width, t.height) >> shift > options.lightmap_side and min(t.width, t.height) >> (shift + 1) >= 1:
        shift += 1
    planes, cover, width, height = reduce(planes, cover, t.width, t.height, shift)
    # k: the brightest 1% of the lit texels clip
    values = sorted(max(r, g, b) for r, g, b, c in zip(planes[0], planes[1], planes[2], cover) if c)
    if not values or values[-1] <= 0.0:
        k, top = 1.0, 0.0
    else:
        top = values[min(len(values) - 1, int(len(values) * 0.99))] or values[-1]
        k = 4.0 / top
        k = lightmap_exposure_k(values, k, exposure, options, log)
        if options.lightmap_k_scale != 1.0:
            log(f"   k {k:.4f} x --lightmap-k-scale {options.lightmap_k_scale:g} = {k * options.lightmap_k_scale:.4f}")
            k *= options.lightmap_k_scale
    means = [sum(v for v, c in zip(plane, cover) if c) / max(1, len(values)) for plane in planes]
    planes = fill(planes, cover, width, height)
    gamma = 1.0 / options.lightmap_gamma
    name = "DXT1" if options.lightmap_format == "dxt1" and min(width, height) >= 4 else "R5G6B5"
    count = h3x_native.level_count(width, height)
    out = []
    picture = b""
    w, h = width, height
    for level in range(count):
        encoded = [[int(min(1.0, max(0.0, v * k * 0.25)) ** gamma * 255.0 + 0.5) for v in plane] for plane in planes]
        if level == 0:
            picture = bytes(v for rgb in zip(*encoded) for v in rgb)
        rows = h3x_native.encode_plain(name, w, h, encoded + [[255] * (w * h)])
        out.append(h3x_native.lay_out_level(name, w, h, rows, False))
        if level + 1 < count:
            planes, w, h = halve_light(planes, w, h)
    # what the numbers look like
    scale_t = k * 0.25
    bins = [0] * 10
    for v in values:
        bins[min(9, int(min(1.0, v * scale_t) * 10))] += 1
    total = max(1, len(values))

    def at(fraction):
        return min(1.0, values[min(len(values) - 1, int(len(values) * fraction))] * scale_t) if values else 0.0
    log(f"lightmap {label}: {t.width}x{t.height}x8 DXT5 -> {width}x{height} {name}, {count} levels, {sum(len(x) for x in out)} bytes; "
        f"{used * 100.0 / (t.width * t.height):.0f}% of its texels are used by a surface")
    log(f"   scale[0] {scale:.5f}; k = {k:.4f} (the percentile's: 4 / the constant term of the 99th percentile, {top:.4f}, = "
        f"{4.0 / top if top else 1.0:.4f}); new scale[0] = 4 / k = {4.0 / k:.5f}")
    log(f"   mean colour of the lit texels, as t = k * c0 / 4: ({means[0] * scale_t:.3f}, {means[1] * scale_t:.3f}, "
        f"{means[2] * scale_t:.3f}); t at the 50th / 75th / 90th / 99th percentile: {at(0.5):.3f} / {at(0.75):.3f} / "
        f"{at(0.9):.3f} / {at(0.99):.3f}; as texels (gamma {options.lightmap_gamma:g}): {at(0.5) ** gamma:.3f} / {at(0.75) ** gamma:.3f} / "
        f"{at(0.9) ** gamma:.3f} / {at(0.99) ** gamma:.3f}")
    log("   t in tenths, share of the lit texels: " + " ".join(f"{b * 100.0 / total:.0f}%" for b in bins))
    sunlit = at(0.9) ** gamma
    multiplier = 1.0 / sunlit if sunlit > 0 else 1.0
    log(f"   the texel of the 90th percentile (a sunlit surface) is {sunlit:.3f}: multiply texels by {multiplier:.3f} for it to be 1; "
        f"written as scale[1]")
    return b"".join(out), width, height, count, h3x_native.format_word(name), (k, multiplier), picture


def apply(m, parts, retail, options, log, cuts=()):
    """Bakes every lightmap of the map. Gives the coefficients bitmaps' primary parts their new bytes, the dominant
    light bitmaps a stand-in, and returns what to change in the tags. cuts: h3x_cut's plan, told what became of
    these resources."""
    if not options.lightmap_side or options.layout != "console":
        return [], {}
    textures = h3x_textures.collect(m, with_users=False)
    by_tag = {}
    for t in textures:
        by_tag.setdefault(t.tag, []).append(t)
    by_segment = {(part.segment, part.tier): part for part in parts}
    by_resource = {cut.resource: cut for cut in cuts}
    patches = []
    baked = {}       # coefficients bitmap tag -> (k, the renderer's multiplier)
    lit = {}         # the lightmap's render geometry resource -> k
    stood_in = set()
    number = 0
    exposure = scenario_camera_fx(m) if options.lightmap_exposure == "camera" else None
    for tag, group in sorted(m.tag_groups.items()):
        if group != "sLdT":
            continue
        d = m.at(m.tag_addresses[tag], 0x58)
        lightmaps = m.block(d + 4, 0x1B4)
        for i in range(lightmaps.count):
            o = lightmaps.offset(i)
            scale = struct.unpack_from(">f", m.tags, o + 8)[0]
            coefficients, dominant = m.u32(o + 0xE0 + 12), m.u32(o + 0xF0 + 12)
            if coefficients == 0xFFFFFFFF or (coefficients & 0xFFFF) not in by_tag:
                continue
            index = coefficients & 0xFFFF
            if index not in baked:
                for t in by_tag[index]:
                    primary = by_segment.get((t.record["segment"], 0))
                    if primary is None or t.pair_index is not None or t.type != 3 or t.depth != 8 or t.split or \
                            xenos.texture_format(t.d3d_format) not in (20, 53) or primary.data is not None:
                        log(f"lightmap {t.tag_name} [{t.image}]: not baked ({t.describe()}): not 8 layers of DXT5, or no data")
                        baked.setdefault(index, None)
                        continue
                    data, width, height, count, word, k, picture = bake_image(
                        t, retail.part(primary), scale, options, log, f"{number} ({t.tag_name.split(chr(92))[-1]} [{t.image}])",
                        exposure)
                    primary.data, primary.length = data, len(data)
                    patches.append((t.control_at, struct.pack(">i", len(data))))
                    patches.append((t.control_at + 0x14, struct.pack(">i", 0)))
                    patches.append((t.format_at, struct.pack(">hhbbbBI", width, height, 1, count, 0, 0, word)))
                    patches.append((t.data_at + 4, struct.pack(">hhb", width, height, 1)))
                    patches.append((t.data_at + 0xA, struct.pack(">h", 0)))
                    patches.append((t.data_at + 0x14, struct.pack(">b", count - 1)))
                    path = f"{options.output[:-4] if options.output.lower().endswith('.map') else options.output}.lightmap{number}.png"
                    write_png(path, width, height, picture)
                    log(f"   picture: {path}")
                    number += 1
                    cut = by_resource.get(t.resource)
                    if cut is not None:
                        cut.shapes = cut.shapes or [h3x_cut.Shape(t)]
                        cut.method, cut.new_primary = "native", len(data)
                        cut.shapes[0].native = (("DXT1" if word & 63 == 18 else "R5G6B5") + " (the baked lightmap)", "bake")
                    baked[index] = k
            if baked.get(index) is None:
                continue
            # coefficient0 = t * scale[0]; texel * scale[1] = 1 on a sunlit surface
            patches.append((o + 8, struct.pack(">f", 4.0 / baked[index][0])))
            patches.append((o + 8 + 0x18, struct.pack(">f", baked[index][1])))
            handle = m.u32(o + 0x130 + 0x7C)
            if handle != 0xFFFFFFFF:
                lit[handle & 0xFFFF] = baked[index][0]
            # the dominant light bitmap: one black block
            index = dominant & 0xFFFF
            if dominant != 0xFFFFFFFF and index in by_tag and index not in stood_in:
                stood_in.add(index)
                for t in by_tag[index]:
                    primary = by_segment.get((t.record["segment"], 0))
                    if primary is None or t.pair_index is not None or xenos.texture_format(t.d3d_format) not in (20, 53) or \
                            primary.data is not None:
                        continue
                    primary.data, primary.length = bytes(16), 16
                    patches.append((t.control_at, struct.pack(">i", 16)))
                    patches.append((t.control_at + 0x14, struct.pack(">i", 0)))
                    patches.append((t.format_at, struct.pack(">hhbbbB", 4, 4, 1, 1, 0, 0)))
                    patches.append((t.data_at + 4, struct.pack(">hhb", 4, 4, 1)))
                    patches.append((t.data_at + 0xA, struct.pack(">h", 0)))
                    patches.append((t.data_at + 0x14, struct.pack(">b", 0)))
                    cut = by_resource.get(t.resource)
                    if cut is not None:
                        cut.method, cut.new_primary = "copy", 16
    return patches, lit


def vertex_colour(word, k, gamma):
    """A per-vertex lighting word (the game's packed vector: file bytes e, b, g, r, signed; value = byte / 127 *
    2^(e / 4)) -> the same light as a lightmap texel, a D3DCOLOR (file bytes a, r, g, b; on the console, whose
    loader reverses each word, b, g, r, a in memory)."""
    e = (word >> 24) - 256 if word >> 24 > 127 else word >> 24
    scale = 2.0 ** (e / 4.0) / 127.0 * k * 0.25
    out = 0xFF
    for shift in (0, 8, 16):        # red, green, blue of the packed vector
        byte = (word >> shift) & 0xFF
        value = (byte - 256 if byte > 127 else byte) * scale
        out = out << 8 | int(min(1.0, max(0.0, value)) ** gamma * 255.0 + 0.5)
    return out


def rewrite_vertices(m, parts, retail, strips, lit, options, log):
    """The per-vertex lighting of the baked lightmaps' geometry (vertex declaration 6: five 32-bit words a vertex,
    word 1 the constant term): word 1 becomes the colour a lightmap texel would have, min(1, k * term / 4) ^ (1 /
    gamma), as a D3DCOLOR the NV2A reads at offset 4 of the 20-byte vertex. The other four words are untouched. The
    game's own decoder of word 1 (geometry_sampling_decode_packed_vector) no longer applies to it."""
    if not lit:
        return
    by_segment = {(part.segment, part.tier): part for part in parts}
    gamma = 1.0 / options.lightmap_gamma
    for strip in strips:
        if strip.resource not in lit:
            continue
        primary = by_segment.get((strip.segment, 0))
        if primary is None:
            continue
        k = lit[strip.resource]
        data = bytearray(primary.data if primary.data is not None else retail.part(primary))
        buffers = vertices = 0
        memo = {}
        for shape in strip.shapes:
            b = shape.buffer
            if b.kind == "index" or b.declaration != 6 or not shape.count:
                continue
            # (h3_campaign.py) a buffer --geometry-light-words stripped keeps the words it names, in rising order, at
            # 4 bytes each (h3x_geometry.py): word 1 is then at 4 x its place among them. Before, such a buffer was
            # passed over and kept the packed constant term the renderer then read as a colour (Valhalla with
            # --geometry-light-words 0,1: a pole red, the bases' inner walls dark)
            if shape.stride == 20:
                per, at = 5, 1
            elif shape.action == "strip" and shape.words and 1 in shape.words and shape.stride == 4 * len(shape.words):
                per, at = len(shape.words), list(shape.words).index(1)
            else:
                continue
            buffers += 1
            vertices += shape.count
            words = list(struct.unpack_from(f">{shape.count * per}I", data, shape.offset))
            for v in range(at, len(words), per):
                word = words[v]
                colour = memo.get(word)
                if colour is None:
                    colour = memo[word] = vertex_colour(word, k, gamma)
                words[v] = colour
            struct.pack_into(f">{len(words)}I", data, shape.offset, *words)
        if buffers:
            primary.data = bytes(data)
            log(f"per-vertex lighting: word 1 of {vertices} vertices in {buffers} buffers of {strip.geometry.name} rewritten "
                f"as the lightmap's colour (k {k:.4f}, gamma {options.lightmap_gamma:g})")
