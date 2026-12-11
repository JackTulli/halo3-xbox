#!/usr/bin/env python3
"""A terrain material's colours baked into one texture (for h3x_resources.py).

The console draws a terrain material ('rmtr') as  A * B * 4 * lightmap * constant:

  A   a layer's own map, tiled as in the retail map: the grain of the rock or the grass.
      It is the texture entry the material's "diffuse map" query names (the postprocess block's
      query_constants[1], the short at +0x76), drawn with that entry's own scale constant.
  B   the colour of the whole terrain, one 256x256 texture laid over it once: the entry the
      "diffuse map green" query names (query_constants[2], +0x78), drawn at scale 1, 1.

This tool chooses A, makes B and rewrites the two queries.

The terrain's colour C(u, v) is the mix of its layers:

    C = sum over the layers of weight * base map * detail map * 2 / the sum of the weights

The layers and weights are the game's own (tu/blamlibxbox/geometry_sampling.cpp
sample_diffuse_textures): the weights are the blend map's red, green, blue and alpha (the blend
map is the query at +0x74), the base maps the entries the retail "diffuse map", "green", "blue"
and "alpha" queries name (+0x76, +0x78, +0x7a, +0x7e), each read at (u, v) times its own scale
(the real constant the entry names in its byte +0x15: four floats, scale x, y, offset x, y).
That function leaves the detail maps out, but in Valhalla the base maps are grey and the colour
is the detail map's (detail_map_m_N for base_map_m_N), so each layer is multiplied by its
detail map, times 2 as the shaders do. A map that repeats goes in as its mean colour.

A is the base map of the layer with the largest total weight in the blend map; where that base
map is a placeholder (a texture of 4x4 texels or less, such as the shared 50% grey), the
layer's detail map, with the detail map's own entry and scale. A layer whose map repeats more
than --terrain-tiling (100) times across the terrain is passed over for the next heaviest that
does not (at 64 texels such tiling is noise). The entry and its scale stay as they are.

B = C / (4 * the mean of A), a colour channel, so that A * B * 4 is C on average. If more than
1% of its texels would pass 1, B is divided further by the factor that brings the 99.5th
percentile to 1, and the factor is reported: the console's constant must be that much larger.
B is a DXT1 with all its levels in the console's layout, held by a bitmap tag the console never
draws (a bump map that has no data in the converted map); the entry of another layer's base map
is pointed at that tag, its scale constant set to 1, 1, 0, 0, and query_constants[2] names it.
The host tag's bitmap_data is left as it was.

The bitmaps that are A of some material get the terrain's size (--policy terrain). The other
base maps of the materials rewritten here are drawn by nothing any more: h3x_cut.py gives them
no data, unless something that is no terrain material uses them too (then what that use allows)
or a terrain material this tool left as it was does (then the terrain's size, as before).
Blend maps are not touched.

What else reads those two queries: the processor's sampler (sample_diffuse_textures, for bounce
light), which cannot read a texture in the console's layout anyway. The collision code's choice
of a material (collisions.cpp) uses only the blend map's query and the tag's own material list.

Pictures are written beside the map: <map>.terrain<N>.png is C, <map>.terrain<N>b.png is B.
"""

import struct

import h3x_cut
import h3x_native
import h3x_pixels as pixels
import h3x_textures
import h3x_xenos as xenos
from h3x_lightmap import write_png


def add_arguments(parser):
    parser.add_argument("--terrain-side", type=int, default=256,
                        help="the side of the colour texture baked for each terrain material (default 256; 0: none)")
    parser.add_argument("--terrain-tiling", type=float, default=100.0,
                        help="a layer whose map repeats more often than this across the terrain is not drawn as "
                             "the terrain's grain if another layer can be (default 100)")


class Reader:
    """A retail texture's levels as red, green, blue, alpha, decoded when first asked for."""

    def __init__(self, texture, parts):
        self.t, self.parts = texture, parts
        self.layout = h3x_textures.layout_of(texture)
        self.channels = h3x_native.channels(texture.d3d_format)
        self.code = h3x_native.SAME.get(texture.d3d_format & 63, texture.d3d_format & 63)
        self.levels = {}

    def level(self, index):
        index = max(0, min(self.t.levels - 1, index))
        if index not in self.levels:
            t = self.t
            part, address = self.layout.level_source(index, t.split)
            w, h = max(t.width >> index, 1), max(t.height >> index, 1)
            rows = pixels.unswap(h3x_cut.read_level(self.layout, index, 0, self.parts[part], address), xenos.endian(t.d3d_format))
            stored = h3x_native.decode_stored(self.code, w, h, rows, t.d3d_format)
            self.levels[index] = (w, h, h3x_native.colour_planes(stored, self.channels))
        return self.levels[index]

    def level_for(self, texels_across):
        """The smallest level that has at least this many texels across."""
        index = 0
        while index + 1 < self.t.levels and (self.t.width >> (index + 1)) >= texels_across:
            index += 1
        return index

    def mean(self):
        """The texture's mean colour (its last level is often 4x4 or 8x8, not one texel)."""
        w, h, planes = self.level(self.t.levels - 1)
        return [sum(plane) / float(len(plane)) for plane in planes[:3]]


def template_names(m):
    """'rmt2' tag index -> its textures' parameter names (string ids at +0x6c; see h3x_policy.material_uses)."""
    from collections import Counter
    import h3mat
    materials = h3mat.Materials(m.path)
    strings = materials.strings
    raw = {}
    for tag in materials.tags.values():
        if tag[1] == "rmt2":
            o = materials.map.at(tag[3], 0x78)
            count, at = materials.block(o + 0x6C)
            raw[tag[0]] = [struct.unpack_from(">I", materials.t, at + 4 * i)[0] for i in range(count)] if at is not None else []
    ids = Counter(value for values in raw.values() for value in values)
    shift = 0x75A
    anchor = [i for i, s in enumerate(strings) if s == "base_map"]
    if anchor and ids and not any(v >> 16 == 0 and v + shift < len(strings) and strings[v + shift] == "base_map" for v in ids):
        shift = anchor[0] - ids.most_common(1)[0][0]
    return {tag: [strings[(v & 0xFFFF) + shift] if (v >> 16) & 0xFF == 0 and (v & 0xFFFF) + shift < len(strings) else ""
                  for v in values] for tag, values in raw.items()}


def settle(options):
    """From the plans: options.terrain_grain, the bitmap tags that are A of some material, and
    options.terrain_undrawn, the base maps of the planned materials that nothing draws any more."""
    plans = options.terrain_plans
    options.terrain_grain = {plan["grain"][0].t.tag for plan in plans}
    bases = set()
    for plan in plans:
        bases |= plan["bases"]
    options.terrain_undrawn = bases - options.terrain_grain - options.terrain_kept


def prepare(m, textures, parts, retail, options, log):
    """Works out every terrain material's colour and which of its maps is drawn as its grain (A): sets
    options.terrain_plans (for make), terrain_grain and terrain_undrawn (for h3x_cut.allowances)."""
    options.terrain_plans, options.terrain_kept = [], set()
    options.terrain_grain, options.terrain_undrawn = set(), set()
    side = getattr(options, "terrain_side", 0)
    if not side or options.layout != "console":
        return
    by_tag = {}
    for t in textures:
        by_tag.setdefault(t.tag, {})[t.image] = t
    by_segment = {(part.segment, part.tier): part for part in parts}
    names_of = template_names(m)
    # a material's postprocess block or its real constants may be shared with other materials (equal blocks are
    # stored once): such a material is reported and left
    shared = {}
    for tag, group in m.tag_groups.items():
        if group.startswith("rm") and group not in ("rmt2", "rmdf", "rmop"):
            post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
            if post.count:
                shared[post.at] = shared.get(post.at, 0) + 1
                block = m.block(post.at + 0x1C, 0x10)
                if block.count:
                    shared[block.at] = shared.get(block.at, 0) + 1
                # (h3_terrainshare.py) its list of textures, which the rewrite changes too (Sandtrap's spine1 and
                # spine2 share one)
                block = m.block(post.at + 0x10, 0x18)
                if block.count:
                    shared[block.at] = shared.get(block.at, 0) + 1
    for tag, group in sorted(m.tag_groups.items(), key=lambda e: m.tag_names.get(e[0], "")):
        if group != "rmtr":
            continue
        short = m.tag_names.get(tag, "?").split(chr(92))[-1]
        post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
        if not post.count:
            continue
        at = post.at
        entries = m.block(at + 0x10, 0x18)
        constants = m.block(at + 0x1C, 0x10)
        query = struct.unpack_from(">6h", m.tags, at + 0x74)
        slots = (query[1], query[2], query[3], query[5])
        handles = [m.u32(entries.offset(i) + 12) for i in range(entries.count)]
        every = {handle & 0xFFFF for handle in handles if handle != 0xFFFFFFFF}

        def texture_of(slot):
            if not 0 <= slot < entries.count:
                return None
            e = entries.offset(slot)
            handle = m.u32(e + 12)
            image = struct.unpack_from(">H", m.tags, e + 0x10)[0]
            t = by_tag.get(handle & 0xFFFF, {}).get(image) if handle != 0xFFFFFFFF else None
            if t is None or t.pair_index is not None or t.type != 0 or h3x_native.channels(t.d3d_format) is None:
                return None
            if t.record["segment"] < 0 or (t.record["segment"], 0) not in by_segment:
                return None
            constant = m.tags[e + 0x15]
            scale = struct.unpack_from(">4f", m.tags, constants.offset(constant)) if constant < constants.count else (1.0, 1.0, 0.0, 0.0)
            primary = by_segment[(t.record["segment"], 0)]
            secondary = by_segment.get((t.record["segment"], 1))
            return Reader(t, (retail.part(primary), retail.part(secondary) if secondary else None)), scale, constant, slot

        blend = texture_of(query[0])
        layers = [texture_of(slot) for slot in slots]
        # each layer's detail map: detail_map_m_N for base_map_m_N
        names = names_of.get(m.u32(at + 12) & 0xFFFF, [])
        details = []
        for slot in slots:
            wanted = names[slot].replace("base_map", "detail_map") if 0 <= slot < len(names) and names[slot].startswith("base_map") else None
            details.append(texture_of(names.index(wanted)) if wanted in names else None)
        present = [c for c in range(4) if layers[c]]
        if blend is None or len(present) < 2:
            log(f"terrain {short}: no blend map, or fewer than two layers the tool can read: left as it is")
            options.terrain_kept |= every
            continue
        if shared.get(at, 0) > 1 or shared.get(constants.at, 0) > 1 or (entries.count and shared.get(entries.at, 0) > 1):
            log(f"terrain {short}: its postprocess block, its constants or its textures are shared with another material: "
                "left as it is")
            options.terrain_kept |= every
            continue

        # C: the terrain's colour
        reader, blend_scale = blend[0], blend[1]
        bw, bh, weights = reader.level(reader.level_for(side))

        def source(layer):
            if layer is None:
                return None
            r, scale = layer[0], layer[1]
            across = max(abs(scale[0]), abs(scale[1]), 1e-6)
            if across > 1.5:
                return 1, 1, [[int(v + 0.5)] for v in r.mean()], scale       # a map that repeats: its mean colour
            lw, lh, planes = r.level(r.level_for(max(1, int(side / across + 0.5))))
            return lw, lh, planes, scale
        sources = [source(layer) for layer in layers]
        detail_sources = [source(detail) if layer else None for layer, detail in zip(layers, details)]
        colour = [[0] * (side * side) for _ in range(3)]
        totals = [0, 0, 0, 0]
        for y in range(side):
            v = (y + 0.5) / side
            row = min(bh - 1, int(v * blend_scale[1] * bh) % bh) * bw
            for x in range(side):
                u = (x + 0.5) / side
                b = row + min(bw - 1, int(u * blend_scale[0] * bw) % bw)
                total = 0
                red = green = blue = 0
                for c in present:
                    w = weights[c][b]
                    if not w:
                        continue
                    totals[c] += w
                    lw, lh, p, scale = sources[c]
                    i = (int((v * scale[1] + scale[3]) * lh) % lh) * lw + int((u * scale[0] + scale[2]) * lw) % lw
                    total += w
                    detail = detail_sources[c]
                    if detail is None:
                        red += w * p[0][i]
                        green += w * p[1][i]
                        blue += w * p[2][i]
                    else:
                        dw, dh, d, scale = detail
                        j = (int((v * scale[1] + scale[3]) * dh) % dh) * dw + int((u * scale[0] + scale[2]) * dw) % dw
                        red += w * min(255, p[0][i] * d[0][j] * 2 // 255)
                        green += w * min(255, p[1][i] * d[1][j] * 2 // 255)
                        blue += w * min(255, p[2][i] * d[2][j] * 2 // 255)
                if total:
                    i = y * side + x
                    colour[0][i], colour[1][i], colour[2][i] = red / total, green / total, blue / total

        # A: the heaviest layer's grain: its base map, or its detail map where the base map is a placeholder
        order = sorted(present, key=lambda c: -totals[c])
        grain = {}
        for c in present:
            base = layers[c]
            placeholder = max(base[0].t.width, base[0].t.height) <= 4 and details[c] is not None
            grain[c] = (details[c] if placeholder else base) + (placeholder,)
        tiling = {c: max(abs(grain[c][1][0]), abs(grain[c][1][1])) for c in present}
        a = next((c for c in order if tiling[c] <= options.terrain_tiling), order[0])
        # B's entry: the lightest other layer's base map entry (not A's entry, nor one that shares A's scale constant)
        b_layer = next((c for c in reversed(order) if c != a and slots[c] != grain[a][3] and layers[c][2] != grain[a][2]), None)
        if b_layer is None:
            log(f"terrain {short}: no second entry to hold its colour texture: left as it is")
            options.terrain_kept |= every
            continue
        options.terrain_plans.append(dict(
            tag=tag, short=short, at=at, entries=entries, constants=constants, query=query, slots=slots, layers=layers,
            details=details, order=order, totals=totals, grain=grain[a], a=a, b_layer=b_layer, colour=colour, side=side,
            passed=None if a == order[0] else tiling[order[0]], every=every,
            bases={handles[slot] & 0xFFFF for slot in slots if 0 <= slot < entries.count and handles[slot] != 0xFFFFFFFF}))
    settle(options)


def hosts(parts, cuts):
    """The bitmap tags that can hold a colour texture: bump maps that get no data and that nothing else is to be
    done with. The last of the list is taken first."""
    by_segment = {(part.segment, part.tier) for part in parts}
    pool = [cut for cut in cuts if cut.method == "none" and not cut.pair and cut.cls == "bump" and len(cut.textures) == 1
            and cut.texture.type == 0 and cut.texture.record["control_size"] == 0x40
            and (cut.texture.record["segment"], 0) in by_segment]
    pool.sort(key=lambda cut: (0 if "riverworld" in cut.texture.tag_name or "bump" in cut.texture.tag_name else 1,
                               cut.texture.tag_name, cut.texture.image), reverse=True)
    return pool


def short_of_hosts(parts, cuts, options, log):
    """True if there are fewer free bitmap tags than planned materials: then the materials without one are left as
    they are, their maps keep their data, and the textures have to be planned again."""
    plans = options.terrain_plans
    count = len(hosts(parts, cuts))
    if count >= len(plans):
        return False
    for plan in plans[count:]:
        log(f"terrain {plan['short']}: no bitmap tag is free to hold its colour texture (bump maps without data hold "
            "them: --policy bump=none): left as it is")
        options.terrain_kept |= plan["every"]
    del plans[count:]
    settle(options)
    return True


def make(m, textures, parts, retail, cuts, options, log):
    """Makes B for every material prepare() planned. Returns ({host resource: (bytes, width, height, levels,
    format word)}, patches)."""
    plans = getattr(options, "terrain_plans", None)
    if not plans:
        return {}, []
    # the tags' handles (salt, index)
    o = m.at(m.tags_header_va, 0x28)
    count, instances = struct.unpack_from(">iI", m.tags, o + 8)
    io = m.at(instances, count * 8)
    salts = {i: struct.unpack_from(">H", m.tags, io + i * 8 + 2)[0] for i in range(count)}
    pool = hosts(parts, cuts)
    out, patches = {}, []
    output = options.output[:-4] if options.output.lower().endswith(".map") else options.output
    last = lambda t: t.tag_name.split(chr(92))[-1]   # noqa: E731
    for number, plan in enumerate(plans):
        short, side, colour = plan["short"], plan["side"], plan["colour"]
        host = pool.pop()
        layers, details, order, totals, slots = plan["layers"], plan["details"], plan["order"], plan["totals"], plan["slots"]
        a_reader, a_scale, a_constant, a_slot, placeholder = plan["grain"]
        write_png(f"{output}.terrain{number}.png", side, side, bytes(int(v + 0.5) for rgb in zip(*colour) for v in rgb))
        a_mean = [max(1.0, v) for v in a_reader.mean()]
        # B = C / (4 * mean(A)); if it clips much, divided further
        planes = [[c * 255.0 / (4.0 * a_mean[k]) for c in colour[k]] for k in range(3)]
        peaks = sorted(max(r, g, b) for r, g, b in zip(*planes))
        over = sum(1 for v in peaks if v > 255.5) / float(len(peaks))
        factor = 1.0
        if over > 0.01:
            factor = peaks[int(len(peaks) * 0.995)] / 255.0
            planes = [[v / factor for v in plane] for plane in planes]
        planes = [[min(255, int(v + 0.5)) for v in plane] for plane in planes]
        write_png(f"{output}.terrain{number}b.png", side, side, bytes(v for rgb in zip(*planes) for v in rgb))
        image = pixels.Image(side, side, planes + [[255] * (side * side)])
        levels = h3x_native.level_count(side, side)
        chunks = []
        for level in range(levels):
            rows = h3x_native.encode_plain("DXT1", image.width, image.height, image.planes)
            chunks.append(h3x_native.lay_out_level("DXT1", image.width, image.height, rows, False))
            if level + 1 < levels:
                image = pixels.halve(image)
        data = b"".join(chunks)
        out[host.resource] = (data, side, side, levels, h3x_native.format_word("DXT1"))

        # B's entry: the lightest other layer's base map entry
        b_layer = plan["b_layer"]
        b_slot, b_constant = slots[b_layer], layers[b_layer][2]
        entries, constants, at, query = plan["entries"], plan["constants"], plan["at"], plan["query"]
        e = entries.offset(b_slot)
        patches.append((e + 12, struct.pack(">I", salts[host.texture.tag] << 16 | host.texture.tag)))
        patches.append((e + 0x10, struct.pack(">H", host.texture.image)))
        if b_constant < constants.count:
            patches.append((constants.offset(b_constant), struct.pack(">4f", 1.0, 1.0, 0.0, 0.0)))
        patches.append((at + 0x76, struct.pack(">hh", a_slot, b_slot)))
        share = sum(totals) or 1
        log(f"terrain {number} {short}: layers by weight "
            + ", ".join(f"{'RGBA'[c]} {totals[c] * 100.0 / share:.0f}% {last(layers[c][0].t)} x{layers[c][1][0]:g},{layers[c][1][1]:g}"
                        + (f" * {last(details[c][0].t)} x{details[c][1][0]:g},{details[c][1][1]:g}" if details[c] else "") for c in order))
        log(f"   A = entry {a_slot} ({'RGBA'[plan['a']]}{', its detail map: the base map is a placeholder' if placeholder else ''}): "
            f"{a_reader.t.tag_name}, scale {a_scale[0]:g}, {a_scale[1]:g} (real constant {a_constant}, as in retail); "
            f"mean ({a_mean[0]:.0f}, {a_mean[1]:.0f}, {a_mean[2]:.0f})"
            + ("" if plan["passed"] is None else f"; the heaviest layer's map repeats {plan['passed']:g} times and was passed over"))
        log(f"   B = entry {b_slot} ({'RGBA'[b_layer]}, was {last(layers[b_layer][0].t)}), scale constant {b_constant} now 1, 1, 0, 0; "
            f"{side}x{side} DXT1, {len(data)} bytes, held by {host.texture.tag_name}; B = C / (4 * mean of A"
            + (f" * {factor:.3f}): {over * 100:.1f}% of the texels would have clipped, so the console's constant must be {factor:.3f} times larger"
               if factor != 1.0 else f"): {over * 100:.2f}% of the texels clip")
            + f"; mean of C ({sum(colour[0]) / len(colour[0]):.0f}, {sum(colour[1]) / len(colour[1]):.0f}, {sum(colour[2]) / len(colour[2]):.0f}), "
            f"mean of B ({sum(planes[0]) // len(planes[0])}, {sum(planes[1]) // len(planes[1])}, {sum(planes[2]) // len(planes[2])})")
        log(f"   queries: diffuse map {query[1]} -> {a_slot}, green {query[2]} -> {b_slot}")
    return out, patches
