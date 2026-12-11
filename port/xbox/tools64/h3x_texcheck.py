#!/usr/bin/env python3
"""Checks the textures of a map h3x_resources.py cut down against the retail map, with the port's
own texture reader instead of the converter's code.

    h3x_texcheck.py <retail.map> <converted.map> [--maps-dir DIR] [--build-dir DIR] [--list]

It compiles port/data/texture_convert.cpp (the Xbox 360 layout, untiling, byte order and block
decoding that the PC build and the console's port/xbox/render/xr_bitmap.c read retail textures
with) into a shared library with the host's g++, then for every texture resource of both maps:

  - builds what the game builds from the resource's control data (the description of
    s_render_texture_descriptor), finds level 0 and the mips in the parts as the game does
    (halo3_bitmap_texture_sources, halo3_bitmap_interleaved_sources) and converts the whole
    texture (xenos_texture_convert); a part shorter than the layout needs fails here;
  - a texture whose description is unchanged must convert to the same bytes in both maps;
  - a texture that lost its top k levels: every level j of the converted texture must be,
    byte for byte, level j + k of the retail texture;
  - a texture that was resampled (it had no level small enough): the retail texture's lowest
    level is decoded and halved here, the converted texture's level 0 decoded, and the mean
    difference is reported (it is what the block encoder loses; no exact answer exists);
  - the bitmap tag's bitmap_data must agree with the description (mipmap_count; width and
    height too, unless the interface draws the bitmap and keeps its authored size).

h3x_resources.py writes with h3x_xenos.py (Python); this reads with texture_convert.cpp (C++):
two implementations of the layout, the second one the game's.
"""

import argparse
import ctypes
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h3x_pixels as pixels  # noqa: E402
import h3x_resources  # noqa: E402
import h3x_textures  # noqa: E402
from h3x_map import MapFile  # noqa: E402

u32 = ctypes.c_uint32


class Desc(ctypes.Structure):
    _fields_ = [(name, u32) for name in ("d3d_format", "dimension", "width", "height", "depth", "levels", "packed_mips")]


class PcLevel(ctypes.Structure):
    _fields_ = [(name, u32) for name in ("width", "height", "depth", "offset", "row_pitch", "slice_pitch", "layer_pitch")]


class PcInfo(ctypes.Structure):
    _fields_ = [("pc_format", u32), ("block_width", u32), ("block_height", u32), ("bytes_per_block", u32),
                ("swizzle", ctypes.c_uint8 * 4), ("signs", ctypes.c_uint8 * 4), ("gamma_channels", u32), ("gamma_mask", u32),
                ("levels", u32), ("layers", u32), ("total_size", u32), ("level", PcLevel * 16)]


class TextureSources(ctypes.Structure):
    _fields_ = [("base", ctypes.c_void_p), ("base_size", ctypes.c_size_t), ("mip", ctypes.c_void_p), ("mip_size", ctypes.c_size_t)]


# the port's output formats (VkFormat numbers) as h3x_pixels formats: (GPUTEXTUREFORMAT to decode as, bytes to flip)
PC_FORMATS = {133: 18, 134: 18, 135: 19, 136: 19, 137: 20, 138: 20, 139: 59, 141: 49, 142: 49,
              9: 2, 10: 2, 16: 10, 17: 10, 37: 6, 38: 6, 44: 6, 91: 26, 92: 26}


def build_library(build_dir):
    data = (os.environ.get("H3X_PORT_DATA") or os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data")))
    source = os.path.join(data, "texture_convert.cpp")
    stamp = hashlib.sha1()
    for name in ("texture_convert.cpp", "texture_convert.h"):
        with open(os.path.join(data, name), "rb") as f:
            stamp.update(f.read())
    os.makedirs(build_dir, exist_ok=True)
    library = os.path.join(build_dir, f"libh3tex-{stamp.hexdigest()[:12]}.so")
    if not os.path.exists(library):
        subprocess.run(["g++", "-std=c++17", "-O2", "-shared", "-fPIC", "-DPORT_MS_ABI=", "-o", library, source], check=True)
    lib = ctypes.CDLL(library)
    for name in ("xenos_texture_convert", "halo3_bitmap_texture_sources", "halo3_bitmap_interleaved_sources",
                 "xenos_texture_get_pc_info"):
        getattr(lib, name).restype = ctypes.c_int
    return lib


class Side:
    """One map: its textures and the bytes of their parts."""

    def __init__(self, path, maps_dir):
        self.m = MapFile(path)
        self.sources = h3x_resources.Sources(self.m, maps_dir, None)
        self.retail = h3x_resources.Retail(self.m, self.sources)
        parts, _ = h3x_resources.collect_parts(self.m)
        self.parts = {(part.segment, part.tier): part for part in parts}
        self.textures = {}
        for t in h3x_textures.collect(self.m):
            self.textures[(t.tag_name, t.image)] = t

    def part(self, texture, tier):
        segment = texture.record["segment"]
        part = self.parts.get((segment, tier)) if segment >= 0 else None
        return None if part is None else self.retail.part(part)

    def drop(self, texture):
        """Frees the pages of a texture's parts (they are read again if another texture needs them)."""
        pass


def description(t):
    return Desc(t.d3d_format, t.type, t.width, t.height, max(t.depth, 1), t.levels, 1 if t.levels > 1 else 0)


def convert(lib, side, t):
    """The whole texture as the port converts it: (PcInfo, bytes), or a string saying why not."""
    primary, secondary = side.part(t, 0), side.part(t, 1)
    if primary is None:
        return "no data"
    pbuf = ctypes.create_string_buffer(primary, len(primary))
    sbuf = ctypes.create_string_buffer(secondary, len(secondary)) if secondary else None
    info = PcInfo()
    if t.pair_index is None:
        desc = description(t)
        sources = TextureSources()
        if not lib.halo3_bitmap_texture_sources(ctypes.byref(desc), int(t.split), pbuf, ctypes.c_size_t(len(primary)),
                                                sbuf, ctypes.c_size_t(len(secondary) if secondary else 0), ctypes.byref(sources)):
            return "the parts are shorter than the layout needs"
    else:
        both = [x for x in side.textures.values() if x.resource == t.resource]
        both.sort(key=lambda x: x.pair_index)
        if len(both) != 2:
            return "half of a pair"
        descs = (Desc * 2)(description(both[0]), description(both[1]))
        splits = (ctypes.c_int * 2)(int(both[0].split), int(both[1].split))
        out_descs = (Desc * 2)()
        out_sources = (TextureSources * 2)()
        if not lib.halo3_bitmap_interleaved_sources(descs, splits, pbuf, ctypes.c_size_t(len(primary)),
                                                    sbuf, ctypes.c_size_t(len(secondary) if secondary else 0), out_descs, out_sources):
            return "the parts are shorter than the pair's layout needs"
        desc, sources = out_descs[t.pair_index], out_sources[t.pair_index]
    if not lib.xenos_texture_get_pc_info(ctypes.byref(desc), ctypes.byref(info)):
        return "a format the port does not convert"
    out = ctypes.create_string_buffer(max(info.total_size, 1))
    if not lib.xenos_texture_convert(ctypes.byref(desc), ctypes.c_void_p(sources.base), ctypes.c_size_t(sources.base_size),
                                     ctypes.c_void_p(sources.mip), ctypes.c_size_t(sources.mip_size), out,
                                     ctypes.c_size_t(info.total_size), ctypes.byref(info)):
        return "the port's converter refused it"
    first = 0 if sources.base else 1     # without its top level the output starts at level 1
    return info, out.raw[:info.total_size], first


def level_bytes(info, data, index):
    """All layers of the index-th level of the output."""
    level = info.level[index]
    return data[level.offset:level.offset + level.layer_pitch * info.layers]


def image_of(info, data, index, layer):
    """The index-th level of the output, one layer, as an h3x_pixels image (None for a format not handled)."""
    fmt = PC_FORMATS.get(info.pc_format)
    if fmt is None:
        return None
    level = info.level[index]
    raw = data[level.offset + layer * level.layer_pitch:level.offset + (layer + 1) * level.layer_pitch]
    if info.pc_format == 142:     # BC5 with the endpoints' top bits flipped: flip them back
        b = bytearray(raw)
        for o in range(0, len(b), 8):
            b[o] ^= 0x80
            b[o + 1] ^= 0x80
        raw = bytes(b)
    elif info.pc_format in (10, 17, 38):
        raw = bytes(v ^ 0x80 for v in raw)
    if info.block_width == 1:
        # rows may be padded: take width texels of each
        n = info.bytes_per_block
        raw = b"".join(raw[y * level.row_pitch:y * level.row_pitch + level.width * n] for y in range(level.height))
    else:
        bw = (level.width + 3) // 4
        raw = b"".join(raw[y * level.row_pitch:y * level.row_pitch + bw * info.bytes_per_block]
                       for y in range((level.height + 3) // 4))
    return pixels.decode(fmt, level.width, level.height, raw)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("retail")
    parser.add_argument("converted")
    parser.add_argument("--maps-dir")
    parser.add_argument("--build-dir", default=os.path.join(tempfile.gettempdir(), "h3x_texcheck"))
    parser.add_argument("--list", action="store_true", help="a line for every texture that changed")
    options = parser.parse_args()
    lib = build_library(options.build_dir)
    maps_dir = options.maps_dir or os.path.dirname(os.path.abspath(options.retail))
    old = Side(options.retail, maps_dir)
    new = Side(options.converted, os.path.dirname(os.path.abspath(options.converted)))
    results = Counter()
    failures = []
    worst = []
    levels_compared = bytes_compared = 0
    if set(old.textures) != set(new.textures):
        failures.append(f"the two maps do not have the same textures: {len(old.textures)} and {len(new.textures)}")
    for key in sorted(old.textures):
        a, b = old.textures[key], new.textures.get(key)
        if b is None:
            continue
        name = f"{key[0]} [{key[1]}]"
        shape_a = (a.width, a.height, a.depth, a.levels, a.type, a.split, a.d3d_format)
        shape_b = (b.width, b.height, b.depth, b.levels, b.type, b.split, b.d3d_format)
        # the tag's bitmap_data against the description
        bw, bh = struct.unpack_from(">hh", new.m.tags, b.data_at + 4)
        count = struct.unpack_from(">b", new.m.tags, b.data_at + 0x14)[0]
        aw, ah = struct.unpack_from(">hh", old.m.tags, a.data_at + 4)
        if shape_a != shape_b and (b.type, b.depth) == (a.type, a.depth):
            # (a record shared with a texture of another level count keeps its count; one shared with an interface
            # bitmap keeps its authored size)
            if count not in (b.levels - 1, struct.unpack_from(">b", old.m.tags, a.data_at + 0x14)[0]):
                failures.append(f"{name}: bitmap_data says {count + 1} levels, the resource {b.levels}")
            if b.interface:
                if (bw, bh) != (aw, ah):
                    failures.append(f"{name}: an interface bitmap whose bitmap_data size changed")
            elif (bw, bh) not in ((b.width, b.height), (aw, ah)):
                failures.append(f"{name}: bitmap_data says {bw}x{bh}, the resource {b.width}x{b.height}")
        if not (b.d3d_format >> 8) & 1 and not (b.d3d_format >> 6) & 3 and (b.d3d_format >> 17) & 1:
            results["in the console's layout (h3x_nativecheck.py checks these)"] += 1
            continue
        ra = convert(lib, old, a)
        rb = convert(lib, new, b)
        if isinstance(ra, str) or isinstance(rb, str):
            if isinstance(ra, str) and ra == rb == "no data":
                results["no data in either map"] += 1
            elif isinstance(ra, str) and not isinstance(rb, str):
                failures.append(f"{name}: the retail texture does not convert ({ra}) and the new one does")
            elif isinstance(ra, str):
                results[f"not converted by the port in either map ({ra})"] += 1
            elif rb == "no data":
                results["given no data (a kind the console never reads)"] += 1
            else:
                failures.append(f"{name}: {rb}")
            continue
        (ia, da, fa), (ib, db, fb) = ra, rb
        if shape_a == shape_b:
            if da == db and fa == fb:
                results["unchanged, the same bytes"] += 1
            else:
                failures.append(f"{name}: unchanged description, different texels")
            continue
        if (a.type, a.depth, a.d3d_format) != (b.type, b.depth, b.d3d_format):
            if a.type == 3 and b.type == 0 and a.d3d_format == b.d3d_format and (b.width, b.height, b.levels) == (4, 4, 1) \
                    and not any(db):
                # h3x_lightmap.py: the dominant light bitmap of a baked lightmap
                results["a lightmap's dominant light array, now one black block"] += 1
            else:
                failures.append(f"{name}: type, depth or format changed")
            continue
        drop = 0
        while (a.width >> drop, a.height >> drop) != (b.width, b.height) and drop < 16:
            drop += 1
        if drop == 16:
            failures.append(f"{name}: {b.width}x{b.height} is no level of {a.width}x{a.height}")
            continue
        if fb != 0:
            failures.append(f"{name}: the new texture has no level 0")
            continue
        if drop <= a.levels - 1:
            if fa > drop:
                failures.append(f"{name}: needs the retail texture's level {drop}, which the retail map does not hold")
                continue
            ok = True
            for j in range(b.levels):
                if j + drop >= a.levels:
                    ok = False
                    break
                la, lb = ia.level[j + drop - fa], ib.level[j]
                if (la.width, la.height) != (lb.width, lb.height) or level_bytes(ia, da, j + drop - fa) != level_bytes(ib, db, j):
                    ok = False
                    break
                levels_compared += 1
                bytes_compared += lb.layer_pitch * ib.layers
            if ok:
                results["cut down, every level the retail texture's own"] += 1
                if options.list:
                    print(f"   {a.width}x{a.height} {a.levels} levels -> {b.width}x{b.height} {b.levels} levels  {name}")
            else:
                failures.append(f"{name}: level {j} is not the retail texture's level {j + drop}")
        else:
            lowest = a.levels - 1
            total = 0.0
            compared = False
            for layer in range(ib.layers):
                expected = image_of(ia, da, lowest - fa, layer)
                actual = image_of(ib, db, 0, layer)
                if expected is None or actual is None:
                    break
                for _ in range(drop - lowest):
                    expected = pixels.halve(expected)
                if (expected.width, expected.height) != (actual.width, actual.height):
                    failures.append(f"{name}: resampled to {actual.width}x{actual.height}, expected {expected.width}x{expected.height}")
                    break
                total = max(total, pixels.difference(expected, actual)[0] / float((1 << expected.bits) - 1))
                compared = True
            if compared:
                results["resampled, close to the halved retail level"] += 1
                worst.append((total, name, f"{a.width}x{a.height} -> {b.width}x{b.height}"))
                if options.list:
                    print(f"   {a.width}x{a.height} {a.levels} levels -> {b.width}x{b.height} resampled, mean error {total * 100:.2f}%  {name}")
            else:
                results["resampled, converts (a format not compared here)"] += 1
    print(f"{os.path.basename(options.converted)} against {os.path.basename(options.retail)}: {len(old.textures)} textures")
    for text, count in results.most_common():
        print(f"  {count:5d}  {text}")
    print(f"  {levels_compared} levels of cut-down textures compared byte for byte, {bytes_compared} bytes")
    worst.sort(reverse=True)
    if worst:
        print("  resampled textures, mean difference from the halved retail level (of full scale): "
              f"median {worst[len(worst) // 2][0] * 100:.2f}%, largest:")
        for error, name, sizes in worst[:5]:
            print(f"     {error * 100:.2f}%  {sizes}  {name}")
        if worst[0][0] > 0.08:
            failures.append(f"a resampled texture is {worst[0][0] * 100:.1f}% off: {worst[0][1]}")
    for text in failures[:40]:
        print("  FAIL", text)
    print("PASS" if not failures else f"FAIL: {len(failures)} problems")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
