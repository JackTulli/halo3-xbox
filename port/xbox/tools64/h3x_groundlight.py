#!/usr/bin/env python3
"""How a level's baked light falls on its terrain materials, along their textures' own axes (for h3x_ground.py).

The Xbox 360 lit a surface through its relief ("bump") maps: the light along the normal the map gives, in the frame of the
vertex's tangent, binormal and normal. The light itself is baked and never moves, so on a surface laid out as one plane the
same texel always has the light from the same side, and its shade can be in the picture. This module reads, from the retail
map, every triangle of the terrain materials with that frame, the light's direction at it (the lightmap's linear terms, or
the level's sun where the triangle has no lightmap), and its size in the world.

    light(m, retail, by_segment) -> Light: sun (a unit vector), and of(material tag) -> Ground or None
"""

import struct

import numpy as np

import h3x_cut
import h3x_geometry
import h3x_pixels as pixels
import h3x_textures
import h3x_xenos as xenos

LUMA = np.array([0.212656, 0.715158, 0.0721856])


# ---------- pictures as arrays

def _blocks(data, width, height, size):
    w, h = (width + 3) // 4, (height + 3) // 4
    return np.frombuffer(data, np.uint8, w * h * size).reshape(h, w, size), w, h


def _spread(texels, width, height):
    """(blocks down, blocks across, 16, channels) -> (height, width, channels)"""
    h, w, _, c = texels.shape
    return texels.reshape(h, w, 4, 4, c).transpose(0, 2, 1, 3, 4).reshape(h * 4, w * 4, c)[:height, :width]


def _colours(block, four):
    c = block[..., :4].astype(np.int32)
    c0, c1 = c[..., 0] | c[..., 1] << 8, c[..., 2] | c[..., 3] << 8
    bits = block[..., 4:8].astype(np.uint32)
    index = bits[..., 0] | bits[..., 1] << 8 | bits[..., 2] << 16 | bits[..., 3] << 24

    def rgb(v):
        r, g, b = v >> 11 & 31, v >> 5 & 63, v & 31
        return np.stack([r * 255 / 31.0, g * 255 / 63.0, b * 255 / 31.0], -1)
    a, b = rgb(c0), rgb(c1)
    wide = np.ones(c0.shape, bool) if four else c0 > c1
    w = wide[..., None]
    palette = np.stack([a, b, np.where(w, (2 * a + b) / 3, (a + b) / 2), np.where(w, (a + 2 * b) / 3, 0)], -2)
    which = (index[..., None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
    out = np.take_along_axis(palette, which[..., None].astype(np.int64), -2)
    alpha = np.where(~wide[..., None] & (which == 3), 0.0, 255.0)
    return out, alpha


def _alphas(block):
    a0, a1 = block[..., 0].astype(np.float64), block[..., 1].astype(np.float64)
    bits = np.zeros(block.shape[:2], np.uint64)
    for k in range(6):
        bits |= block[..., 2 + k].astype(np.uint64) << np.uint64(8 * k)
    six = (a0 > a1)[..., None]
    k = np.arange(1, 7)
    seven = ((7 - k) * a0[..., None] + k * a1[..., None]) / 7
    k5 = np.arange(1, 5)
    five = np.concatenate([((5 - k5) * a0[..., None] + k5 * a1[..., None]) / 5, np.zeros(a0.shape + (1,)),
                           np.full(a0.shape + (1,), 255.0)], -1)
    palette = np.concatenate([a0[..., None], a1[..., None], np.where(six, seven, five)], -1)
    which = (bits[..., None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)
    return np.take_along_axis(palette, which.astype(np.int64), -1)


def stored(texture, parts, level, layer=0):
    """A retail texture's level as stored: (height, width, 4) of 0 to 255, the channels x, y, z, w."""
    layout = h3x_textures.layout_of(texture)
    part, address = layout.level_source(level, texture.split)
    w, h = max(texture.width >> level, 1), max(texture.height >> level, 1)
    code = texture.d3d_format & 63
    raw = pixels.unswap(h3x_cut.read_level(layout, level, layer, parts[part], address), xenos.endian(texture.d3d_format))
    raw = bytes(raw)
    if code in (18, 51):
        block, _, _ = _blocks(raw, w, h, 8)
        colour, alpha = _colours(block, False)
        return _spread(np.concatenate([colour, alpha[..., None]], -1), w, h)
    if code in (20, 53):
        block, _, _ = _blocks(raw, w, h, 16)
        colour, _ = _colours(block[..., 8:], True)
        return _spread(np.concatenate([colour, _alphas(block[..., :8])[..., None]], -1), w, h)
    if code == 49:
        block, _, _ = _blocks(raw, w, h, 16)
        x, y = _alphas(block[..., :8]), _alphas(block[..., 8:])
        return _spread(np.stack([x, y, x * 0, x * 0 + 255], -1), w, h)
    image = pixels.decode(code, w, h, raw)
    one = float((1 << image.bits) - 1)
    planes = [np.array(p, np.float64).reshape(h, w) * 255.0 / one for p in image.planes]
    while len(planes) < 4:
        planes.append(np.full((h, w), 255.0))
    return np.stack(planes[:4], -1)


def relief(texture, parts, level):
    """A relief map's level: (height, width, 2), the normal's x and y, -1 to 1."""
    t = stored(texture, parts, level)[..., :2]
    out = []
    for c in range(2):
        sign = (texture.d3d_format >> (9 + 2 * c)) & 3
        v = t[..., c]
        if sign == 1:       # two's complement
            b = np.rint(v)
            v = np.where(b >= 128, b - 256, b) / 127.0
        else:
            v = v / 127.5 - 1.0
        out.append(np.clip(v, -1, 1))
    return np.stack(out, -1)


# ---------- the level

def dhenn3(w):
    w = w.astype(np.int64)
    x, y, z = w & 0x3FF, (w >> 10) & 0x7FF, (w >> 21) & 0x7FF
    x, y, z = np.where(x & 0x200, x - 0x400, x), np.where(y & 0x400, y - 0x800, y), np.where(z & 0x400, z - 0x800, z)
    n = np.stack([x / 511.0, y / 1023.0, z / 1023.0], 1)
    return n / np.maximum(np.linalg.norm(n, axis=1), 1e-6)[:, None]


class Ground:
    """The triangles of one terrain material: P (n, 3, 3), UV (n, 3, 2), frames T, B, N (n, 3, 3), light (n, 3: the baked
    light's linear part, luminance, world axes), level (n: its constant part), lit (n: has a lightmap)."""


class Light:
    def __init__(self):
        self.grounds, self.sun, self.notes = {}, None, []

    def of(self, tag):
        return self.grounds.get(tag)


def lightmap_terms(texture, primary, scales):
    """(the constant term, (3 linear terms as a vector)) in luminance, and where a surface uses the texel."""
    parts = (primary, None)
    s = []
    for i in range(4):
        a, b = stored(texture, parts, 0, 2 * i), stored(texture, parts, 0, 2 * i + 1)
        w = a[..., 3] * b[..., 3]
        if i == 0:
            cover = w > 0
        s.append(((a[..., :3] + b[..., :3]) * (2 / 255.0) - 2.0) @ LUMA * w * scales[i] / 255.0 ** 2)
    # Halo's order: E(n) = 0.282095 s0 + 0.325735 (-x s3 - y s1 + z s2)
    return s[0], np.stack([-s[3], -s[1], s[2]], -1), cover


def light(m, primary_of, wanted):
    """wanted: the tags of the materials ('rmtr') to read. primary_of(record) -> a resource's retail primary part."""
    out = Light()
    T = m.tags
    geos = {g.resource: g for g in h3x_geometry.collect(m)}
    maps = {t.tag: t for t in h3x_textures.collect(m, with_users=False) if t.type == 3 and t.depth == 8}
    bsps = {m.u32(m.at(m.tag_addresses[t]) + 0): m.at(m.tag_addresses[t]) for t, g in m.tag_groups.items() if g == "sbsp"}
    gathered = {tag: [] for tag in wanted}
    suns = []
    for tag, group in m.tag_groups.items():
        if group != "sLdT":
            continue
        blocks = m.block(m.at(m.tag_addresses[tag]) + 4, 0x1B4)
        for number in range(blocks.count):
            l = blocks.offset(number)
            b0 = bsps.get(m.u32(l + 4))
            g = geos.get(m.u32(l + 0x130 + 0x7C) & 0xFFFF)
            if b0 is None or g is None:
                continue
            data = primary_of(g.record)
            if data is None:
                continue
            mats = m.block(b0 + 0xC0, 0x24)
            tag_of = [m.u32(mats.offset(k) + 12) & 0xFFFF for k in range(mats.count)]
            if not set(tag_of) & set(wanted):
                continue
            terms = None
            lm = maps.get(m.u32(l + 0xE0 + 12) & 0xFFFF)
            if lm is not None and not lm.split:
                scales = [struct.unpack_from(">f", T, l + 8 + 0x18 * i)[0] for i in range(4)]
                pr = primary_of(lm.record)
                if pr is not None:
                    terms = lightmap_terms(lm, pr, scales)
                    size = np.linalg.norm(terms[1], axis=-1)
                    strong = terms[2] & (size > np.percentile(size[terms[2]], 90))
                    suns.append((terms[1][strong] / size[strong][:, None]).sum(0))
            _read(m, l, b0, g, data, tag_of, wanted, terms, gathered)
    if suns:
        s = sum(suns)
        out.sun = s / np.linalg.norm(s)
    for tag, runs in gathered.items():
        if not runs:
            continue
        q = Ground()
        for k in ("P", "UV", "T", "B", "N", "light", "level", "lit"):
            setattr(q, k, np.concatenate([r[k] for r in runs]))
        out.grounds[tag] = q
    return out


def _read(m, l, b0, g, data, tag_of, wanted, terms, gathered):
    T = m.tags
    geo = l + 0x130
    vb, ib = g.vertex_buffers, g.index_buffers
    clusters, inst = m.block(b0 + 0xB4, 0xDC), m.block(b0 + 0x1B0, 0x78)
    meshes, comp = m.block(geo + 4, 0x4C), m.block(geo + 0x10, 0x2C)

    def add(mesh_index, compression, place):
        o = meshes.offset(mesh_index)
        parts = m.block(o, 0x10)
        v, ix = struct.unpack_from(">8h", T, o + 0x18), struct.unpack_from(">2h", T, o + 0x28)
        kind_i = T[o + 0x30]
        if v[0] < 0 or ix[0] < 0:
            return
        runs = [struct.unpack_from(">hhHH", T, parts.offset(p)) for p in range(parts.count)]
        if not any(0 <= r[0] < len(tag_of) and tag_of[r[0]] in wanted for r in runs):
            return
        B, I = vb[v[0]], ib[ix[0]]
        raw = np.frombuffer(data, np.uint8, B.count * B.stride, B.offset).reshape(B.count, B.stride)
        if B.stride == 32 and B.declaration == 1:
            f = raw[:, :20].copy().view(">f4").astype(np.float64)
            P, U, at = f[:, :3], f[:, 3:5], 20
        elif B.stride == 24 and B.declaration == 2:
            w = raw[:, :12].copy().view(">u2").astype(np.float64) / 65535
            c = struct.unpack_from(">10f", T, comp.offset(compression) + 4)
            P = np.stack([c[0] + (c[1] - c[0]) * w[:, 0], c[2] + (c[3] - c[2]) * w[:, 1], c[4] + (c[5] - c[4]) * w[:, 2]], 1)
            U = np.stack([c[6] + (c[7] - c[6]) * w[:, 4], c[8] + (c[9] - c[8]) * w[:, 5]], 1)
            at = 12
        else:
            return
        N, X, Y = (dhenn3(raw[:, a:a + 4].copy().view(">u4")[:, 0]) for a in (at, at + 4, at + 8))
        UL = None
        if place is None and 0 <= v[1] < len(vb) and vb[v[1]].declaration == 4 and vb[v[1]].count == B.count:
            UL = np.frombuffer(data, ">u2", B.count * 2, vb[v[1]].offset).reshape(-1, 2) / 65535.0
        if place is not None:
            scale, Q, t = place
            P = scale * (P @ Q) + t
            N, X, Y = N @ Q, X @ Q, Y @ Q
        idx = np.frombuffer(data, ">u2", I.size // 2, I.offset).astype(np.int64)
        for mat, _, first, count in runs:
            if not (0 <= mat < len(tag_of) and tag_of[mat] in wanted):
                continue
            run = idx[first:first + count]
            if kind_i == 5:
                tri = np.stack([run[:-2], run[1:-1], run[2:]], 1)
                tri = tri[(tri != 0xFFFF).all(1)]
            else:
                tri = run[:len(run) // 3 * 3].reshape(-1, 3)
            tri = tri[(tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])]
            if not len(tri):
                continue
            light, level, lit = np.zeros((len(tri), 3)), np.zeros(len(tri)), np.zeros(len(tri), bool)
            if UL is not None and terms is not None:
                at_ = UL[tri].mean(1)
                h, w = terms[0].shape
                y, x = np.clip((at_[:, 1] * h).astype(int), 0, h - 1), np.clip((at_[:, 0] * w).astype(int), 0, w - 1)
                lit = terms[2][y, x]
                light, level = np.where(lit[:, None], terms[1][y, x], 0), np.where(lit, terms[0][y, x], 0)
            gathered[tag_of[mat]].append(dict(P=P[tri], UV=U[tri], T=X[tri], B=Y[tri], N=N[tri], light=light, level=level, lit=lit))

    for k in range(clusters.count):
        index = m.s16(clusters.offset(k) + 0x9C)
        if 0 <= index < meshes.count:
            add(index, 0, None)
    definitions = _definitions(m, b0)
    for k in range(inst.count):
        o = inst.offset(k)
        d = m.s16(o + 0x34)
        if not 0 <= d < len(definitions):
            continue
        f = struct.unpack_from(">13f", T, o)
        if 0 <= definitions[d][0] < meshes.count:
            add(*definitions[d], (f[0], np.array(f[1:10]).reshape(3, 3), np.array(f[10:13])))


def _definitions(m, b0):
    """the instanced geometry definitions of a BSP: (mesh index, compression index)"""
    handle = m.u32(b0 + 0x37C) & 0xFFFF
    if handle >= m.resources.count:
        return []
    r = m.resource(handle)
    if not r["valid"]:
        return []
    c = h3x_geometry.fixup_information(m)[0] + r["control_offset"]
    ctl = bytes(m.tags[c:c + r["control_size"]])
    fix = {}
    s = m.at(r["fixups"], r["fixup_count"] * 8)
    for k in range(r["fixup_count"]):
        loc, val = struct.unpack_from(">II", m.tags, s + k * 8)
        fix[loc & 0x1FFFFFFF] = val
    root = r["root"] & 0x1FFFFFFF
    n = struct.unpack_from(">I", ctl, root + 12)[0]
    if not n or root + 16 not in fix:
        return []
    q = fix[root + 16] & 0x1FFFFFFF
    return [struct.unpack_from(">hh", ctl, q + 0xB8 * k + 0xB0) for k in range(n)]


class Summary:
    """A material's light in one place: area (square world units), wu (world units along u and along v for one 1.0 of the
    texture coordinate), sun (the light's direction along tangent, binormal, normal, the mean over the lit area: shorter than 1
    where the surfaces' textures turn different ways), direct (the light's one-sidedness, 0 to about 1.2)"""


def summary(ground, sun, weigh=None):
    q = Summary()
    P, UV = ground.P, ground.UV
    e1, e2 = P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]
    d1, d2 = UV[:, 1] - UV[:, 0], UV[:, 2] - UV[:, 0]
    area = np.linalg.norm(np.cross(e1, e2), axis=1) / 2
    det = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
    good = (np.abs(det) > 1e-12) & (area > 1e-9)
    du = np.where(good[:, None], (e1 * d2[:, 1:] - e2 * d1[:, 1:]) / np.where(good, det, 1)[:, None], 0)
    dv = np.where(good[:, None], (e2 * d1[:, :1] - e1 * d2[:, :1]) / np.where(good, det, 1)[:, None], 0)
    w = area * good if weigh is None else area * good * weigh
    total = max(w.sum(), 1e-9)
    q.area, q.triangles = float(area.sum()), len(P)
    q.wu = (float((np.linalg.norm(du, axis=1) * w).sum() / total), float((np.linalg.norm(dv, axis=1) * w).sum() / total))
    T, B, N = (getattr(ground, k).mean(1) for k in ("T", "B", "N"))
    # the vertices' tangents against the texture's own direction (1: along it)
    unit = lambda a: a / np.maximum(np.linalg.norm(a, axis=1), 1e-9)[:, None]      # noqa: E731
    T, B, N = unit(T), unit(B), unit(N)
    q.along = (float(((unit(du) * T).sum(1) * w).sum() / total), float(((unit(dv) * B).sum(1) * w).sum() / total))
    size = np.linalg.norm(ground.light, axis=1)
    way = np.where(ground.lit[:, None] & (size > 1e-6)[:, None], ground.light / np.maximum(size, 1e-6)[:, None], sun[None])
    strength = np.where(ground.lit, size, np.median(size[ground.lit]) if ground.lit.any() else 1.0)
    local = np.stack([(way * T).sum(1), (way * B).sum(1), (way * N).sum(1)], 1)
    facing = np.maximum(local[:, 2], 0) > 0
    ww = w * strength * facing
    q.sun = tuple((local * ww[:, None]).sum(0) / max(ww.sum(), 1e-9))
    q.direct = float((np.where(ground.lit, size / np.maximum(ground.level, 1e-6), 0) * w).sum() / max((w * ground.lit).sum(), 1e-9))
    q.up = float((np.abs(N[:, 2]) * w).sum() / total)
    q.uv = tuple(float(f(UV[..., c])) for c in (0, 1) for f in (np.min, np.max))
    return q


def main():
    import sys
    import zlib
    from h3x_map import MapFile
    for path in sys.argv[1:]:
        m = MapFile(path)
        pages = {}

        def primary_of(record):
            (p, at, _), _ = m.segment(record["segment"])
            if p not in pages:
                r = m.page(p)
                if r["shared"] != -1:
                    return None
                m.f.seek(m.resource_base() + r["offset"])
                raw = m.f.read(r["compressed"])
                pages[p] = raw if r["codec"] == -1 else zlib.decompress(raw, -15)
            return pages[p][at:]
        wanted = {t for t, g in m.tag_groups.items() if g == "rmtr"}
        lights = light(m, primary_of, wanted)
        print("#####", path.split("/")[-1], "sun", None if lights.sun is None else tuple(round(float(v), 3) for v in lights.sun))
        for tag in sorted(wanted, key=lambda t: m.tag_names.get(t, "")):
            g = lights.of(tag)
            name = m.tag_names.get(tag, "?").split("\\")[-1]
            if g is None:
                print(f"  {name:32s} not on the level")
                continue
            q = summary(g, lights.sun if lights.sun is not None else np.array([0, 0, 1.0]))
            print(f"  {name:32s} {q.triangles:6d} triangles {q.area:8.0f} wu2, 1.0 = {q.wu[0]:6.1f} x {q.wu[1]:6.1f} wu, uv {q.uv[0]:.2f}..{q.uv[1]:.2f} "
                  f"{q.uv[2]:.2f}..{q.uv[3]:.2f}, tangents {q.along[0]:+.2f} {q.along[1]:+.2f}, sun {q.sun[0]:+.2f} {q.sun[1]:+.2f} {q.sun[2]:+.2f}, "
                  f"direct {q.direct:.2f}, up {q.up:.2f}")


if __name__ == "__main__":
    main()
