#!/usr/bin/env python3
"""The ground, layer by layer, with its relief (build 107; for h3x_resources.py, --terrain-ground=FILE).

A terrain material ('rmtr') of Halo 3 mixes up to four layers by its blend map; each layer is its base map times its detail
map, lit through one or two relief ("bump") maps, all repeating at scales of their own. The console draws such a ground in two
passes (xr_game.c, "a terrain's layers"): first  A * B * light, A a repeating map and B a picture of the whole ground's
colours; then, over it,  (1 - the shares of up to three layers + each share * that layer's map / its mean).

Before, A and the layers' maps were the retail maps cut down, B held a repeating map only as its mean colour, and no relief
was drawn at all. This tool makes the pictures those passes need out of ALL of a layer's maps:

  a tile    one repeating picture: a layer's detail map, times what repeats a whole number of times in it, times the shade
            of its relief maps. The console's level light is baked and the sun stands still, so on a ground laid out as one
            plane every texel of a tile always has the sun from the same side: h3x_groundlight.py finds that side from the
            level's own geometry and lightmap, along the texture's axes. The shade is the sky's even share, the sun along the
            relief's normal, the shadows the relief's own bumps throw (its height is worked out from its slopes) and a little
            darkness in its hollows, 1 on average: the ground's brightness does not change.
            A tile is stored so that its mean (in linear light) is one half in every channel: the whole range the second pass
            can show, and the finest colours DXT1 can give. Its slow changes from one side to the other are evened out
            ("flatten"): they are what makes a repeating map show from afar.
  B         the colours: every base map that repeats slowly enough is in it as it is, at its own scale, mixed by the blend map
            itself: that is what broke up the repetition on the Xbox 360. A map in a tile goes in as its mean. Slow relief
            maps can be shaded into it too.
  weights   the layers' shares, ready to draw, much finer than the 64 texels the renderer made for itself.

FILE (JSON): {"tiles": {name: {"side": 512, "repeat": [70, 140], "maps": [[bitmap, times], ...],
                               "relief": [[bitmap or "luma", times, strength], ...], "flatten": 0.5, "sky": 0.3}},
              "materials": {name: {"colour": [512, 1024], "weights": [256, 512],
                                   "grain": tile or [tile, u, v], "under": [layers A lies under],
                                   "layers": {"0": tile or [tile, u, v], ...},
                                   "relief": {"2": [[bitmap, u, v, strength], ...]}}}}
Bitmaps are named by the last part of their tags' names. "times": how often the bitmap repeats inside the tile (a whole
number). "luma": a relief made from the tile's own brightness. Layers that name the same tile at the same scale share one of
the second pass's three places. --ground-side N, --ground-colour F, --ground-weights F: the tiles' largest side and the
others' sizes times F, for a console with less memory; a tile with "room": 2 may be twice as large as N.

The renderer finds the weights by their entry's scale constant: 1, 1, the places, 107; the places are three numbers of four
bits, 1 + 2 * the layer + (0 its base map entry, 1 its detail map entry), the first the lowest.
"""

import fnmatch
import json
import os
import struct

try:
    import numpy as np
    import h3x_groundlight as groundlight
except ImportError:     # (the converter carries no numpy: only --terrain-ground needs it)
    np = groundlight = None

import h3x_display
import h3x_native
import h3x_textures
from h3x_lightmap import write_png

MARK = 107.0
GAMMA = 2.2
HALF = 0.5 ** GAMMA


def add_arguments(parser):
    parser.add_argument("--terrain-ground", default=None, metavar="FILE",
                        help="(build 107) the terrain materials FILE names get tiles with their relief lit in, a colour texture "
                             "with their slow maps, and weights of their own (h3x_ground.py)")
    parser.add_argument("--ground-side", type=int, default=512, help="the largest side of a ground's tile (default 512)")
    parser.add_argument("--ground-colour", type=float, default=1.0, help="the colour textures' sides times this")
    parser.add_argument("--ground-weights", type=float, default=1.0, help="the weights' sides times this")


# ---------- reading

class Picture:
    """A retail bitmap: its levels in linear light (or its slopes, for a relief map)."""

    def __init__(self, texture, parts):
        self.t, self.parts, self.cache = texture, parts, {}
        self.fields = h3x_native.channels(texture.d3d_format)

    def level(self, index, relief=False):
        key = (index, relief)
        if key not in self.cache:
            if relief:
                n = groundlight.relief(self.t, self.parts, index)
                flat = np.minimum((n ** 2).sum(-1), 0.96)
                size = np.sqrt((n ** 2).sum(-1))
                n = n * np.minimum(1, 0.98 / np.maximum(size, 1e-6))[..., None]
                self.cache[key] = (n / np.sqrt(1 - flat)[..., None]).astype(np.float32)
            else:
                s = groundlight.stored(self.t, self.parts, index)
                planes = [s[..., f] if f <= 3 else np.full(s.shape[:2], 255.0 if f == 5 else 0.0) for f in self.fields]
                if getattr(self.t, "to_display", False):
                    planes = [np.interp(p, np.arange(256), h3x_display.TABLE) for p in planes[:3]] + planes[3:]
                out = np.stack(planes, -1) / 255.0
                out[..., :3] = out[..., :3] ** GAMMA
                self.cache[key] = out.astype(np.float32)
        return self.cache[key]

    def size(self, index):
        return max(self.t.width >> index, 1), max(self.t.height >> index, 1)

    def mean(self):
        index = 0
        while index + 1 < self.t.levels and max(self.size(index)) > 128:
            index += 1
        return self.level(index)[..., :3].mean((0, 1)).astype(np.float64)

    def sample(self, width, height, u, v, relief=False):
        """width x height texels that hold u by v repeats of the picture, each the mean of what it covers."""
        index = 0
        while index + 1 < self.t.levels and min(self.size(index + 1)[0] / (width / u), self.size(index + 1)[1] / (height / v)) >= 0.99 \
                and min(self.size(index + 1)) >= 4:
            index += 1
        source = self.level(index, relief)
        h, w = source.shape[:2]
        many = max(1, min(4, int(np.ceil(max(w / (width / u), h / (height / v)) - 0.01))))
        out = 0.0
        for a in range(many):
            y = ((np.arange(height) + (a + 0.5) / many) / height * v * h - 0.5) % h
            y0 = np.floor(y).astype(int)
            fy = (y - y0)[:, None, None].astype(np.float32)
            for b in range(many):
                x = ((np.arange(width) + (b + 0.5) / many) / width * u * w - 0.5) % w
                x0 = np.floor(x).astype(int)
                fx = (x - x0)[None, :, None].astype(np.float32)
                top = source[y0 % h][:, x0 % w] * (1 - fx) + source[y0 % h][:, (x0 + 1) % w] * fx
                low = source[(y0 + 1) % h][:, x0 % w] * (1 - fx) + source[(y0 + 1) % h][:, (x0 + 1) % w] * fx
                out = out + top * (1 - fy) + low * fy
        return out / many ** 2


# ---------- the relief's shade

def _waves(h, w):
    return np.fft.fftfreq(w)[None, :] * 2 * np.pi, np.fft.fftfreq(h)[:, None] * 2 * np.pi


def height_of(slopes):
    """The height (in texels) of a repeating relief whose normals lean by slopes (x / z, y / z)."""
    kx, ky = _waves(*slopes.shape[:2])
    a, b = np.fft.fft2(-slopes[..., 0]), np.fft.fft2(-slopes[..., 1])
    k = kx ** 2 + ky ** 2
    k[0, 0] = 1
    f = (-1j * kx * a - 1j * ky * b) / k
    f[0, 0] = 0
    return np.fft.ifft2(f).real


def blur(a, sigma):
    """a repeating picture (height, width, ...) blurred"""
    kx, ky = _waves(*a.shape[:2])
    g = np.exp(-(kx ** 2 + ky ** 2) * sigma ** 2 / 2)
    if a.ndim == 3:
        g = g[..., None]
    return np.fft.ifft2(np.fft.fft2(a, axes=(0, 1)) * g, axes=(0, 1)).real


def shade(slopes, sun, sky=0.3, hollow=0.22, shadows=0.6):
    """The light on a relief over the light on a flat ground, 1 on average. sun: along u, along v, up."""
    h, w = slopes.shape[:2]
    length = np.sqrt(1 + (slopes ** 2).sum(-1))
    u, v, up = sun
    direct = np.maximum(0, slopes[..., 0] * u + slopes[..., 1] * v + up) / length / up
    height = height_of(slopes)
    flat = np.hypot(u, v)
    if flat > 0.05 and shadows:
        # the bumps between a texel and the sun
        rise, steps = up / flat, 14
        over = np.zeros((h, w))
        for j in range(1, steps + 1):
            d = j * max(1.0, w / 256.0)
            x, y = u / flat * d, v / flat * d
            x0, y0 = int(np.floor(x)), int(np.floor(y))
            fx, fy = x - x0, y - y0
            at = lambda dx, dy: np.roll(height, (-(y0 + dy), -(x0 + dx)), (0, 1))     # noqa: E731
            there = (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy
            over = np.maximum(over, there - height - d * rise)
        direct = direct * (1 - shadows * np.clip(over / (0.6 * max(1.0, w / 256.0)), 0, 1))
    deep = 0.0
    for sigma in (w / 128.0, w / 40.0):
        part = height - blur(height, sigma)
        deep = deep + np.clip(part / max(2.0 * part.std(), 1e-6), -1, 1) * min(1.0, part.std() * 128.0 / w * 2.2)
    out = (sky + (1 - sky) * direct) * (1 + hollow * deep)
    return np.maximum(out, 0.05) / np.maximum(out, 0.05).mean()


# ---------- writing DXT blocks

def _off(d, hue):
    """How far off a colour is by its difference; hue: what its hue counts for beside its light"""
    light = d @ groundlight.LUMA
    return light ** 2 + hue * ((d - light[..., None]) ** 2).sum(-1)


def _pack565(c, hue):
    """(n, 3), 0 to 255 -> the words, and the colours they stand for: of the eight nearest, the one that keeps the hue"""
    top = np.array([31, 63, 31])
    low = np.floor(c * top / 255.0).astype(np.int64)
    best, word, seen = np.full(len(c), np.inf), np.zeros(len(c), np.int64), np.zeros((len(c), 3))
    for up in range(8):
        k = np.minimum(low + [up & 1, up >> 1 & 1, up >> 2], top)
        e = np.stack([k[:, 0] << 3 | k[:, 0] >> 2, k[:, 1] << 2 | k[:, 1] >> 4, k[:, 2] << 3 | k[:, 2] >> 2], 1).astype(np.float64)
        off = _off(e - c, hue)
        better = off < best
        best = np.where(better, off, best)
        word[better] = (k[:, 0] << 11 | k[:, 1] << 5 | k[:, 2])[better]
        seen[better] = e[better]
    return word, seen


def _pad(image):
    h, w = image.shape[:2]
    return np.pad(image, ((0, -h % 4), (0, -w % 4), (0, 0)), "edge")


def _to_blocks(image):
    image = _pad(image)
    h, w, c = image.shape
    return image.reshape(h // 4, 4, w // 4, 4, c).transpose(0, 2, 1, 3, 4).reshape(-1, 16, c)


def dxt_colour(blocks):
    """(n, 16, 3), 0 to 255 -> (n, 8) bytes: four-colour blocks, the ends fitted to the texels"""
    n = len(blocks)
    x = blocks.astype(np.float64)
    mean = x.mean(1, keepdims=True)
    # (near-greys must not turn green or pink: there the hue counts for more)
    hue = 0.6 + 4 * np.clip(1 - np.ptp(mean[:, 0], axis=1) / np.maximum(mean[:, 0].max(1), 1) / 0.2, 0, 1)
    d = x - mean
    cov = np.einsum("nij,nik->njk", d, d)
    axis = np.ones((n, 3)) * [0.299, 0.587, 0.114]
    for _ in range(8):
        axis = np.einsum("njk,nk->nj", cov, axis) + 1e-9
        axis /= np.abs(axis).max(1, keepdims=True)
    axis /= np.linalg.norm(axis, axis=1, keepdims=True)
    t = np.einsum("nij,nj->ni", d, axis)
    lo, hi = t.min(1, keepdims=True), t.max(1, keepdims=True)
    inset = (hi - lo) / 16
    a, b = mean[:, 0] + axis * (hi - inset), mean[:, 0] + axis * (lo + inset)
    best = np.full(n, np.inf)
    out = np.zeros((n, 2), np.int32)
    which = np.zeros((n, 16), np.int64)
    for turn in range(4):
        wa, ca = _pack565(np.clip(a, 0, 255), hue)
        wb, cb = _pack565(np.clip(b, 0, 255), hue)
        palette = np.stack([ca, cb, (2 * ca + cb) / 3, (ca + 2 * cb) / 3], 1)
        away = _off(x[:, :, None] - palette[:, None], hue[:, None, None])
        pick = away.argmin(-1)
        error = np.take_along_axis(away, pick[..., None], -1)[..., 0].sum(1)
        better = error < best
        best = np.where(better, error, best)
        out[better, 0], out[better, 1] = wa[better], wb[better]
        which[better] = pick[better]
        if turn == 3:
            break
        # the ends that fit these texels best
        f = np.array([1, 0, 2 / 3, 1 / 3])[pick]
        g = 1 - f
        aa, bb, ab = (f * f).sum(1), (g * g).sum(1), (f * g).sum(1)
        det = aa * bb - ab * ab
        ok = det > 1e-6
        p, q = np.einsum("ni,nij->nj", f, x), np.einsum("ni,nij->nj", g, x)
        s = np.where(ok, det, 1)[:, None]
        a = np.where(ok[:, None], (p * bb[:, None] - q * ab[:, None]) / s, a)
        b = np.where(ok[:, None], (q * aa[:, None] - p * ab[:, None]) / s, b)
    # four colours: the first end the larger word (equal: every texel the first)
    swap = out[:, 0] < out[:, 1]
    out[swap] = out[swap][:, ::-1]
    which[swap] = np.array([1, 0, 3, 2])[which[swap]]
    which[out[:, 0] == out[:, 1]] = 0
    bits = (which.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype(np.uint32)
    data = np.zeros(n, [("a", "<u2"), ("b", "<u2"), ("i", "<u4")])
    data["a"], data["b"], data["i"] = out[:, 0], out[:, 1], bits
    return np.frombuffer(data.tobytes(), np.uint8).reshape(n, 8)


def dxt_alpha(blocks):
    """(n, 16), 0 to 255 -> (n, 8) bytes"""
    n = len(blocks)
    x = blocks.astype(np.float64)
    hi, lo = np.rint(x.max(1)).astype(np.int64), np.rint(x.min(1)).astype(np.int64)
    k = np.arange(1, 7)
    palette = np.concatenate([hi[:, None], lo[:, None], ((7 - k) * hi[:, None] + k * lo[:, None]) / 7], 1)
    pick = np.abs(x[:, :, None] - palette[:, None]).argmin(-1).astype(np.uint64)
    pick[hi == lo] = 0
    bits = np.zeros(n, np.uint64)
    for i in range(16):
        bits |= pick[:, i] << np.uint64(3 * i)
    out = np.zeros((n, 8), np.uint8)
    out[:, 0], out[:, 1] = hi, lo
    for i in range(6):
        out[:, 2 + i] = (bits >> np.uint64(8 * i)) & np.uint64(255)
    return out


def encode(image, alpha=False):
    blocks = _to_blocks(image)
    if not alpha:
        return dxt_colour(blocks[..., :3]).tobytes()
    return np.concatenate([dxt_alpha(blocks[..., 3]), dxt_colour(blocks[..., :3])], 1).tobytes()


def halve(a):
    h, w = a.shape[:2]
    if h > 1:
        a = (a[0::2] + a[1::2]) / 2
    if w > 1:
        a = (a[:, 0::2] + a[:, 1::2]) / 2
    return a


def coded(linear):
    return np.clip(linear, 0, 1) ** (1 / GAMMA) * 255


def texture_of(linear, plain=None):
    """All the levels of a picture in linear light (plain: of numbers, RGBA, as they are) -> (bytes, w, h, levels, word)"""
    a = linear if plain is None else plain
    h, w = a.shape[:2]
    levels = h3x_native.level_count(w, h)
    out = []
    for level in range(levels):
        out.append(encode(coded(a)) if plain is None else encode(a, True))
        if level + 1 < levels:
            a = halve(a)
    return b"".join(out), w, h, levels, h3x_native.format_word("DXT1" if plain is None else "DXT5")


# ---------- the plan

class Material:
    pass


def _pair(value):
    """a tile or [tile, u, v] -> (tile, (u, v) or None)"""
    return (value, None) if isinstance(value, str) else (value[0], (float(value[1]), float(value[2])))


def prepare(m, textures, parts, retail, options, log, shared, names_of):
    """Which terrain materials this tool makes: sets options.ground (None: none). Returns the tags it takes."""
    options.ground = None
    path = getattr(options, "terrain_ground", None)
    if not path or options.layout != "console":
        return set()
    if np is None:
        raise SystemExit("--terrain-ground: the ground is painted with numpy (python -m pip install numpy)")
    if not os.path.exists(path):
        path = os.path.join(os.path.dirname(os.path.abspath(__file__)), path)
    recipe = json.load(open(path))
    by_segment = {(part.segment, part.tier): part for part in parts}
    by_tag, by_name = {}, {}
    for t in textures:
        by_tag.setdefault(t.tag, {})[t.image] = t
        if t.type == 0 and t.pair_index is None and t.image == 0 and (t.record["segment"], 0) in by_segment:
            by_name.setdefault(t.tag_name.split(chr(92))[-1], t)
    pictures = {}

    def picture(t):
        if t is None or t.type != 0 or t.pair_index is not None or t.record["segment"] < 0 or \
                (t.record["segment"], 0) not in by_segment:
            return None
        if id(t) not in pictures:
            low = by_segment.get((t.record["segment"], 1))
            pictures[id(t)] = Picture(t, (retail.part(by_segment[(t.record["segment"], 0)]), retail.part(low) if low else None))
        return pictures[id(t)]

    taken, users = {}, _users(m)
    for tag, group in sorted(m.tag_groups.items(), key=lambda e: m.tag_names.get(e[0], "")):
        short = m.tag_names.get(tag, "?").split(chr(92))[-1]
        if group != "rmtr" or short not in recipe["materials"]:
            continue
        post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
        if not post.count:
            continue
        g = Material()
        g.tag, g.short, g.wish, g.at = tag, short, recipe["materials"][short], post.at
        g.entries, g.constants = m.block(g.at + 0x10, 0x18), m.block(g.at + 0x1C, 0x10)
        g.fellows = users.get(g.at, set()) | users.get(g.constants.at, set()) | users.get(g.entries.at, set())
        g.query = struct.unpack_from(">6h", m.tags, g.at + 0x74)
        g.slots = (g.query[1], g.query[2], g.query[3], g.query[5])
        g.names = names_of.get(m.u32(g.at + 12) & 0xFFFF, [])

        def entry(i):
            """(picture or None, (scale u, v), the constant)"""
            if not 0 <= i < g.entries.count:
                return None, (1.0, 1.0), 255
            e = g.entries.offset(i)
            handle, constant = m.u32(e + 12), m.tags[e + 0x15]
            t = by_tag.get(handle & 0xFFFF, {}).get(struct.unpack_from(">H", m.tags, e + 0x10)[0]) if handle != 0xFFFFFFFF else None
            scale = struct.unpack_from(">4f", m.tags, g.constants.offset(constant)) if constant < g.constants.count else (1.0, 1.0, 0.0, 0.0)
            return picture(t), scale, constant
        g.blend = entry(g.query[0])
        if g.blend[0] is None or tuple(g.blend[1]) != (1.0, 1.0, 0.0, 0.0):
            log(f"ground {short}: no blend map, or one that does not lie once over the ground: not made")
            continue
        g.layers = {}
        for c in range(4):
            i = g.slots[c]
            if 0 <= i < g.entries.count and i + 1 < len(g.names) and g.names[i].startswith("base_map") and \
                    g.names[i + 1].startswith("detail_map"):
                g.layers[c] = dict(at=i, base=entry(i), detail=entry(i + 1),
                                   bumps=[k for k in (i + 2, i + 3) if k < len(g.names) and "bump" in g.names[k]])
        if len(g.layers) < 2 or sum(len(q["bumps"]) for q in g.layers.values()) < 2:
            log(f"ground {short}: fewer than two layers, or no entries to hold its pictures: not made")
            continue
        g.every = {m.u32(g.entries.offset(i) + 12) & 0xFFFF for i in range(g.entries.count)
                   if m.u32(g.entries.offset(i) + 12) != 0xFFFFFFFF}
        g.blend_tag = m.u32(g.entries.offset(g.query[0]) + 12) & 0xFFFF
        taken[tag] = g
    _together(taken, log)
    if not taken:
        return set()
    ground = Material()
    ground.recipe, ground.materials, ground.picture, ground.by_name = recipe, taken, picture, by_name

    def primary_of(record):
        part = by_segment.get((record["segment"], 0))
        return retail.part(part) if part else None
    ground.light = groundlight.light(m, primary_of, set(taken))
    ground.tiles = _tiles(ground, options)
    ground.count = len(ground.tiles) + 2 * len(taken)
    options.ground = ground
    # nothing draws the materials' own maps any more
    ground.undrawn = set().union(*(g.every - {g.blend_tag} for g in taken.values()))
    return set(taken)


def _users(m):
    """The offsets of the materials' postprocess blocks, constants and texture lists -> the materials (tags) that use them:
    equal blocks are stored once."""
    users = {}
    for tag, group in m.tag_groups.items():
        if group.startswith("rm") and group not in ("rmt2", "rmdf", "rmop"):
            post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
            if post.count:
                for block in (post, m.block(post.at + 0x10, 0x18), m.block(post.at + 0x1C, 0x10)):
                    if block.count:
                        users.setdefault(block.at, set()).add(tag)
    return users


def _together(taken, log):
    """(build 108) Materials that share their constants or texture lists are made together, or not at all: with the same
    grain and layers the values written there are the same (make: one gain for all of them)."""
    while True:
        out = [tag for tag, g in taken.items() if any(
            f not in taken or any(taken[f].wish.get(k) != g.wish.get(k) for k in ("grain", "layers")) for f in g.fellows)]
        if not out:
            return
        for tag in out:
            log(f"ground {taken[tag].short}: its postprocess block, its constants or its textures are shared with a material "
                "that is not made, or not alike: not made")
            del taken[tag]


def _tiles(ground, options):
    """name -> dict(def, suns: what the light is over every material that draws it)"""
    out = {}
    up = np.array([0.0, 0.0, 1.0])
    for g in ground.materials.values():
        uses = [(_pair(g.wish["grain"]), set(g.wish.get("under", [])))]
        uses += [(_pair(v), {int(k)}) for k, v in g.wish.get("layers", {}).items()]
        lit = ground.light.of(g.tag)
        g.sun = _way(lit, ground.light.sun if ground.light.sun is not None else up) if lit is not None else None
        for (name, _), _ in uses:
            d = ground.recipe["tiles"][name]
            at = out.setdefault(name, dict(wish=d, name=name, sums=np.zeros(5)))
            if g.sun is not None:
                at["sums"] += g.sun
    return out


def _way(lit, sun):
    """(sums, over a material's lit area: the light along u, along v, up, its sideways size, the area)"""
    e1, e2 = lit.P[:, 1] - lit.P[:, 0], lit.P[:, 2] - lit.P[:, 0]
    area = np.linalg.norm(np.cross(e1, e2), axis=1) / 2
    unit = lambda a: a / np.maximum(np.linalg.norm(a, axis=-1), 1e-9)[..., None]     # noqa: E731
    size = np.linalg.norm(lit.light, axis=1)
    way = np.where((lit.lit & (size > 1e-6))[:, None], lit.light / np.maximum(size, 1e-6)[:, None], sun[None])
    q = np.stack([(way * unit(getattr(lit, k).mean(1))).sum(1) for k in "TBN"], 1)
    w = area * (q[:, 2] > 0.05)
    return np.array([(q[:, 0] * w).sum(), (q[:, 1] * w).sum(), (q[:, 2] * w).sum(), (np.hypot(q[:, 0], q[:, 1]) * w).sum(), w.sum()])


def sun_of(sums):
    """The side a picture's light comes from: where its surfaces mostly agree, theirs; where their textures turn every way, the
    picture's top, weaker. Its height as on the level, at least 35 degrees."""
    if sums is None or sums[4] <= 0:
        return (0.0, -0.45, 0.89), 0.0
    u, v, up, side = sums[:4] / sums[4]
    agree = float(np.hypot(u, v) / max(side, 1e-6))
    if agree < 0.25:
        d = np.array([0.0, -1.0])
    else:
        d = np.array([u, v]) / np.hypot(u, v)
    ratio = min(1.4, side / max(up, 0.2)) * max(0.6, min(1.0, 0.35 + agree))
    n = np.sqrt(1 + ratio * ratio)
    return (float(d[0] * ratio / n), float(d[1] * ratio / n), float(1 / n)), agree


# ---------- making

def make_tile(ground, tile, options, log):
    d = tile["wish"]
    side = min(int(d.get("side", 512)), options.ground_side * int(d.get("room", 1)))
    w = h = side
    colour = np.ones((h, w, 3))
    for name, times in d.get("maps", []):
        p = ground.picture(ground.by_name.get(name))
        if p is None:
            raise ValueError(f"--terrain-ground: tile {tile['name']}: no bitmap {name}")
        colour = colour * p.sample(w, h, times, times)[..., :3]
    mean = colour.mean((0, 1))
    if d.get("maps"):
        colour = colour / mean
    flatten = float(d.get("flatten", 0.5))
    if flatten and d.get("maps"):
        slow = np.maximum(blur(colour, w / 7.0), 0.05)
        colour = colour / slow ** flatten
    slopes = np.zeros((h, w, 2))
    for name, times, strength in d.get("relief", []):
        if name == "luma":
            lum = blur(np.log(np.maximum(colour @ groundlight.LUMA, 0.05)), 0.7 * w / 256.0)
            slopes += -np.stack([np.roll(lum, -1, 1) - np.roll(lum, 1, 1), np.roll(lum, -1, 0) - np.roll(lum, 1, 0)], -1) / 2 * \
                strength * w / 256.0
        else:
            p = ground.picture(ground.by_name.get(name))
            if p is None:
                raise ValueError(f"--terrain-ground: tile {tile['name']}: no relief map {name}")
            slopes += p.sample(w, h, times, times, True)[..., :2] * strength
    sun, agree = sun_of(tile["sums"] if tile["sums"][4] > 0 else None)
    factor = np.ones((h, w))
    if d.get("relief"):
        factor = shade(slopes, sun, float(d.get("sky", 0.3)), float(d.get("hollow", 0.22)))
        colour = colour * factor[..., None]
    sharp = max(float(d.get("sharp", 0)), 0.35 if side <= 256 else 0)
    if sharp and d.get("maps"):
        # (a cut-down picture is softer than the original: a little of it back)
        colour = np.maximum(colour + sharp * (colour - blur(colour, 0.8)), 0.02)
    # its mean one half; what would be more than the second pass shows is cut off, and the mean put right again
    for _ in range(3):
        colour = np.clip(colour / colour.mean((0, 1)) * HALF, 0, 1)
    spread = coded(colour) @ groundlight.LUMA
    log(f"ground tile {tile['name']}: {w}x{h}, " + " * ".join(f"{n} x{t}" for n, t in d.get("maps", [])) +
        "".join(f" | relief {n} x{t} ({s:g})" for n, t, s in d.get("relief", [])) +
        f"; the sun from {sun[0]:+.2f} {sun[1]:+.2f} {sun[2]:+.2f} (agree {agree:.2f}); its shade {np.percentile(factor, 5):.2f} to "
        f"{np.percentile(factor, 95):.2f}; texels {np.percentile(spread, 5):.0f} to {np.percentile(spread, 95):.0f} of 255")
    tile["picture"] = colour
    return colour


def shares_of(g, w, h):
    """(h, w, 4): each layer's share of the ground"""
    raw = np.maximum(g.blend[0].sample(w, h, 1, 1), 0).astype(np.float64)
    raw[..., :3] = raw[..., :3] ** (1 / GAMMA)      # (weights, not colours)
    for c in range(4):
        if c not in g.layers:
            raw[..., c] = 0
    total = raw.sum(-1, keepdims=True)
    return np.where(total > 1e-4, raw / np.maximum(total, 1e-4), 0)


def make_material(ground, g, options, log, output, most=4):
    wish = g.wish
    size = lambda key, factor, least: [max(least, int(v * factor)) for v in wish[key]]       # noqa: E731
    grain, grain_scale = _pair(wish["grain"])
    under = {int(c) for c in wish.get("under", [])}
    place_of, places = {}, []
    for c in sorted(g.layers):
        v = wish.get("layers", {}).get(str(c))
        if v is None:
            continue
        name, scale = _pair(v)
        scale = scale or tuple(float(s) for s in ground.recipe["tiles"][name]["repeat"])
        if (name, scale) not in places:
            places.append((name, scale))
        place_of[c] = places.index((name, scale))
    if len(places) > 3:
        raise ValueError(f"--terrain-ground: {g.short}: more than three tiles besides the grain")
    # ---- the weights
    w, h = size("weights", options.ground_weights, 32)
    s = shares_of(g, w, h)
    weights = np.zeros((h, w, 4))
    for c, place in place_of.items():
        weights[..., place] += s[..., c]
    for c in under:
        weights[..., 3] += s[..., c]
    # ---- the colours
    w, h = size("colour", options.ground_colour, 64)
    s = shares_of(g, w, h)
    colour = np.zeros((h, w, 3))
    notes = []
    sun = sun_of(g.sun)[0]
    for c, q in g.layers.items():
        if s[..., c].max() < 1e-3:
            continue
        in_tile = set()
        for name in ([places[place_of[c]][0]] if c in place_of else []) + ([grain] if c in under else []):
            in_tile |= {n for n, _ in ground.recipe["tiles"][name].get("maps", [])}
        own = np.ones(3)
        for kind in ("base", "detail"):
            p, scale, _ = q[kind]
            if p is None:
                continue
            tail = p.t.tag_name.split(chr(92))[-1]
            if kind == "detail" and max(p.t.width, p.t.height) <= 4 and p.mean().max() < 1e-3:
                continue
            u, v = abs(scale[0]), abs(scale[1])
            if tail in in_tile or max(u / w, v / h) > 0.3 or max(p.t.width, p.t.height) <= 4:
                value = p.mean()
            else:
                value = p.sample(w, h, u, v)[..., :3]
                notes.append(f"{'RGBA'[c]} {tail} x{u:g},{v:g}")
            own = own * value * (2.0 ** GAMMA if kind == "detail" else 1.0)
        for name, u, v, strength in wish.get("relief", {}).get(str(c), []):
            p = ground.picture(ground.by_name.get(name))
            slopes = p.sample(w, h, u, v, True)[..., :2] * strength
            own = own * shade(slopes, sun, hollow=0.15, shadows=0)[..., None]
            notes.append(f"{'RGBA'[c]} relief {name} x{u:g},{v:g}")
        colour = colour + s[..., c:c + 1] * (own ** (1 / GAMMA))        # (the console's passes mix coded values)
    # ("bright": one number, or one for each channel; "contrast": how far from its mean each place is, 1 as the original's)
    contrast = float(wish.get("contrast", 1.0))
    if contrast != 1.0:
        middle = np.maximum(colour.mean((0, 1)), 1e-3)
        colour = middle * (np.maximum(colour, 1e-4) / middle) ** contrast
    colour = colour * np.array(wish.get("bright", 1.0), dtype=float) * ground.bright(g.short)
    # drawn as 4 * B * A * light, A one half on average: B = C / 2
    peaks = colour.max(-1)
    gain = next((k for k in (4, 2) if k <= most and (peaks * k / 2 > 1.0).mean() <= 0.005), 1)
    stored = np.clip(colour * gain / 2, 0, 1) ** GAMMA
    write_png(f"{output}.ground_{g.short}.png", w, h, np.clip(colour * 255 + 0.5, 0, 255).astype(np.uint8).tobytes())
    log(f"ground {g.short}: grain {grain} under {''.join('RGBA'[c] for c in sorted(under)) or 'nothing'}; "
        + ", ".join(f"{''.join('RGBA'[c] for c in sorted(place_of) if place_of[c] == i)} {n} x{u:g},{v:g}" for i, (n, (u, v)) in enumerate(places))
        + f"; weights {weights.shape[1]}x{weights.shape[0]} (shares " + " ".join(f"{'RGBA'[c]} {s[..., c].mean() * 100:.0f}%" for c in g.layers)
        + f"), colours {w}x{h} stored {gain} times brighter, mean {' '.join(f'{v * 255:.0f}' for v in colour.mean((0, 1)))}, "
        f"in them: {', '.join(notes) or 'means only'}")
    return places, (grain, grain_scale or tuple(float(v) for v in ground.recipe["tiles"][grain]["repeat"])), weights * 255, stored, gain


def make(m, options, log, pool, salts, bright):
    """Every picture into a host. Returns ({host resource: (bytes, width, height, levels, word)}, patches)."""
    ground = getattr(options, "ground", None)
    if ground is None:
        return {}, []
    ground.bright = bright
    output = options.output[:-4] if options.output.lower().endswith(".map") else options.output
    out, patches, total = {}, [], [0, 0, 0]

    def place(data, kind):
        host = pool.pop()
        out[host.resource] = data
        total[kind] += len(data[0])
        return host.texture
    held = {}
    for name, tile in sorted(ground.tiles.items()):
        held[name] = place(texture_of(make_tile(ground, tile, options, log)), 0)
        p = coded(tile["picture"])
        write_png(f"{output}.tile_{name}.png", p.shape[1], p.shape[0], (p + 0.5).astype(np.uint8).tobytes())
    # what every picture stands for: the blend maps of the materials it is drawn with (h3x_zones.py: a campaign level loads it
    # where it loads them)
    ground.stands, listed, written = {}, {}, {}
    quiet = lambda *_: None     # noqa: E731
    for g in ground.materials.values():
        if g.entries.at in listed:      # (the same textures and so the same pictures as another's)
            patches.append((g.at + 0x76, listed[g.entries.at]))
            continue
        most = min([4] + [make_material(ground, ground.materials[f], options, quiet, output)[4] for f in sorted(g.fellows)
                          if len(g.fellows) > 1 and ground.materials[f].constants.at == g.constants.at])
        places, (grain, scale), weights, colours, gain = make_material(ground, g, options, log, output, most)
        weights_at, colours_at = place(texture_of(None, weights), 1), place(texture_of(colours), 2)
        for t in [held[grain], weights_at, colours_at] + [held[name] for name, _ in places]:
            ground.stands.setdefault(t.tag, set()).add(g.blend_tag)
        # the entries: the grain in the first layer's base map entry, the tiles in the base and detail map entries after it
        maps = [i for c in sorted(g.layers) for i in (g.layers[c]["at"], g.layers[c]["at"] + 1)]
        bumps = [i for c in sorted(g.layers) for i in g.layers[c]["bumps"]]
        layer_at = {i: 1 + 2 * c + k for c in g.layers for k, i in enumerate((g.layers[c]["at"], g.layers[c]["at"] + 1))}
        code = 0
        wanted = [(maps[0], held[grain], (*scale, 0.0, 0.0))]
        for number, (name, scale) in enumerate(places):
            wanted.append((maps[1 + number], held[name], (*scale, 0.0, 0.0)))
            code |= layer_at[maps[1 + number]] << (4 * number)
        # (the colours' constant: their gain, and what a surface without the lightmap multiplies them by: h3x_albedo.py)
        wanted.append((bumps[0], colours_at, (1.0, 1.0, float(gain) if gain > 1 else 0.0, 2.0 / gain)))
        wanted.append((bumps[1], weights_at, (1.0, 1.0, float(code), MARK)))
        # constants only these materials' maps use
        kept = {m.tags[g.entries.offset(g.query[0]) + 0x15]}
        ours = set(maps) | set(bumps)
        for i in range(g.entries.count):
            if i not in ours:
                kept.add(m.tags[g.entries.offset(i) + 0x15])
        for f in g.fellows:             # (nor what another material with the same constants keeps)
            other = ground.materials[f]
            if other.constants.at == g.constants.at and other.entries.at != g.entries.at:
                theirs = {i for q in other.layers.values() for i in [q["at"], q["at"] + 1] + q["bumps"]}
                kept |= {m.tags[other.entries.offset(i) + 0x15] for i in range(other.entries.count) if i not in theirs}
        free = sorted({m.tags[g.entries.offset(i) + 0x15] for i in ours} - kept - {255})
        free = [c for c in free if c < g.constants.count]
        if len(free) < len(wanted):
            raise ValueError(f"--terrain-ground: {g.short}: {len(wanted)} constants needed, {len(free)} free")
        used = set()
        for (i, texture, value), constant in zip(wanted, free):
            e = g.entries.offset(i)
            patches.append((e + 12, struct.pack(">I", salts[texture.tag] << 16 | texture.tag)))
            patches.append((e + 0x10, struct.pack(">H", texture.image)))
            patches.append((e + 0x15, bytes([constant])))
            value = struct.pack(">4f", *value)
            if written.setdefault(g.constants.offset(constant), value) != value:
                raise ValueError(f"--terrain-ground: {g.short}: a constant it shares would need two values")
            patches.append((g.constants.offset(constant), value))
            used.add(i)
        for i in maps:
            if i not in used:
                patches.append((g.entries.offset(i) + 12, struct.pack(">I", 0xFFFFFFFF)))
        listed[g.entries.at] = struct.pack(">hh", maps[0], bumps[0])
        patches.append((g.at + 0x76, listed[g.entries.at]))
    log(f"ground: {len(ground.materials)} materials; {len(held)} tiles {total[0] / 1024:.0f} KB, weights {total[1] / 1024:.0f} KB, "
        f"colours {total[2] / 1024:.0f} KB; {len(pool)} bitmap tags left to hold more")
    return out, patches


def main():
    """h3x_ground.py <retail.map> <recipe.json> <out prefix> [options]: the pictures alone, nothing written to a map."""
    import argparse
    import h3x_hash
    import h3x_resources as res
    import h3x_terrain
    from h3x_map import MapFile
    parser = argparse.ArgumentParser()
    parser.add_argument("map")
    parser.add_argument("recipe")
    parser.add_argument("output")
    add_arguments(parser)
    options = parser.parse_args()
    options.layout, options.terrain_ground = "console", options.recipe
    m = MapFile(options.map)
    near = os.path.dirname(os.path.abspath(options.map))
    retail = res.Retail(m, res.Sources(m, near, h3x_hash.find_salt(near=(near,))))
    parts, _ = res.collect_parts(m)
    textures = h3x_textures.collect(m)
    prepare(m, textures, parts, retail, options, print, h3x_terrain.shared_blocks(m), h3x_terrain.template_names(m))
    ground = options.ground
    ground.bright = lambda short: 1.0
    for name, tile in sorted(ground.tiles.items()):
        p = coded(make_tile(ground, tile, options, print))
        write_png(f"{options.output}.tile_{name}.png", p.shape[1], p.shape[0], (p + 0.5).astype(np.uint8).tobytes())
    for g in ground.materials.values():
        make_material(ground, g, options, print, options.output)


if __name__ == "__main__":
    main()
