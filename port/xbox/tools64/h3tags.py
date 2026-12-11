#!/usr/bin/env python3
"""Breaks down the tags of a Halo 3 map read straight from the retail disc image.

    h3tags.py <halo3.iso> <map name> [out_dir]

Writes <out_dir>/<map>_groups.csv (resident bytes per tag group),
<out_dir>/<map>_tags.csv (every tag: group, name, resident bytes) and
<out_dir>/<map>_bitmaps.csv (every texture: tag, image, type, format, size, mips,
memory at native size and with its largest side capped at 512/256/128/64),
and prints a summary.

Layouts come from the decompiled game (include/):
  cache/cache_file_header.h   s_cache_file_header (0x3000, big-endian)
  tag_files/tag_types.h       s_tag_block 12, cache_file_tag_instance 8, cache_file_tag_group 16
  bitmaps/bitmap_group_definitions.h  bitmap_group 0xA4 (bitmaps block at 0x60)
  bitmaps/bitmap_data.h       bitmap_data 48
The tag section is read whole into memory at tag_memory_base, as the game does
(file offset tags_offset + section_address_to_offsets[2], total_tags_size bytes), so a tag
address A is at buffer offset A - base.
A tag's resident size is the distance to the next tag in memory: the cache builder
writes each tag's root and blocks together."""

import csv
import os
import struct
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import iso_get  # noqa: E402

# include/bitmaps/bitmap_formats.h: name, bits per pixel, block-compressed
FORMATS = {
    0: ("a8", 8, False), 1: ("y8", 8, False), 2: ("ay8", 8, False), 3: ("a8y8", 16, False),
    6: ("r5g6b5", 16, False), 8: ("a1r5g5b5", 16, False), 9: ("a4r4g4b4", 16, False),
    10: ("x8r8g8b8", 32, False), 11: ("a8r8g8b8", 32, False),
    14: ("dxt1", 4, True), 15: ("dxt3", 8, True), 16: ("dxt5", 8, True),
    17: ("a4r4g4b4_font", 16, False), 20: ("rgbfp32", 96, False), 22: ("v8u8", 16, False),
    23: ("g8b8", 16, False), 24: ("abgrfp32", 128, False), 25: ("abgrfp16", 64, False),
    26: ("q8w8v8u8", 32, False), 27: ("a2r10g10b10", 32, False), 28: ("a16b16g16r16", 64, False),
    29: ("v16u16", 32, False), 30: ("dxt3a", 4, True), 31: ("dxt5a", 4, True),
    32: ("dxt3a_1111", 4, True), 33: ("dxn", 8, True), 34: ("ctx1", 4, True),
    35: ("dxt3a_alpha", 4, True), 36: ("dxt3a_mono", 4, True), 37: ("dxt5a_alpha", 4, True),
    38: ("dxt5a_mono", 4, True), 39: ("dxn_mono_alpha", 8, True),
}
TYPES = {0: "2d", 1: "3d", 2: "cube", 3: "array"}
CAPS = (512, 256, 128, 64)


def be32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def level_bytes(w, h, d, fmt):
    name, bpp, block = FORMATS.get(fmt, ("?", 32, False))
    if block:
        w, h = max(4, (w + 3) // 4 * 4), max(4, (h + 3) // 4 * 4)
    return w * h * d * bpp // 8


def image_bytes(w, h, d, fmt, levels, faces):
    total = 0
    for _ in range(max(1, levels)):
        total += level_bytes(w, h, d, fmt) * faces
        if w == 1 and h == 1 and d == 1:
            break
        w, h, d = max(1, w // 2), max(1, h // 2), max(1, d // 2)
    return total


def capped(w, h, d, levels, cap):
    """Drops top mip levels until the largest side is at most cap (as a lower max_resolution would)."""
    while max(w, h) > cap and levels > 1:
        w, h, d = max(1, w // 2), max(1, h // 2), max(1, d // 2)
        levels -= 1
    while max(w, h) > cap:  # no mips to drop: shrink anyway
        w, h, d = max(1, w // 2), max(1, h // 2), max(1, d // 2)
    return w, h, d, levels


class Map:
    def __init__(self, f, pos, length):
        f.seek(pos)
        self.h = f.read(0x3000)
        h = self.h
        if h[:4] != b"head":
            sys.exit("not a cache file")
        self.tags_header, self.tags_offset, self.total = struct.unpack_from(">III", h, 0x10)
        self.base = be32(h, 0x2E8)
        self.sec_addr = struct.unpack_from(">4i", h, 0x46C)
        # header offsets are section addresses: file offset = address + section_address_to_offsets[section]
        # (sections: 0 debug = string ids and tag names, 1 resources, 2 tags, 3 localization)
        f.seek(pos + self.tags_offset + self.sec_addr[2])
        self.t = f.read(self.total)
        self.f, self.pos = f, pos
        self.names = self.read_names()

    def at(self, va, size):
        o = va - self.base
        if va == 0 or o < 0 or o + size > len(self.t):
            return None
        return o

    def read_names(self):
        h = self.h
        count, buf_off, buf_size, idx_off = struct.unpack_from(">iIiI", h, 0x2B4)
        for delta in (0, self.sec_addr[0]):  # absolute, or relative to the debug section
            try:
                self.f.seek(self.pos + idx_off + delta)
                idx = struct.unpack(f">{count}i", self.f.read(4 * count))
                self.f.seek(self.pos + buf_off + delta)
                buf = self.f.read(buf_size)
            except struct.error:
                continue
            names = []
            ok = 0
            for o in idx:
                if 0 <= o < len(buf):
                    s = buf[o:buf.index(b"\0", o)].decode("latin-1", "replace")
                    ok += s.isprintable() and len(s) > 0
                else:
                    s = ""
                names.append(s)
            if count and ok > count * 0.9:
                return names
        return []

    def tags(self):
        o = self.at(self.tags_header, 0x28)
        group_count, groups_va, inst_count, inst_va = struct.unpack_from(">iIiI", self.t, o)
        if self.t[o + 0x24:o + 0x28] != b"tags":
            sys.exit("tags header signature missing")
        go = self.at(groups_va, group_count * 16)
        groups = []
        for i in range(group_count):
            g = self.t[go + i * 16: go + i * 16 + 4].decode("latin-1")
            groups.append(g)
        io = self.at(inst_va, inst_count * 8)
        out = []
        for i in range(inst_count):
            gi, salt, va = struct.unpack_from(">hHI", self.t, io + i * 8)
            if gi < 0 or va == 0:
                continue
            name = self.names[i] if i < len(self.names) else ""
            out.append([i, groups[gi], name, va, 0])
        # resident size: distance to the next tag (the last runs to the section's end)
        by_addr = sorted(out, key=lambda e: e[3])
        for a, b in zip(by_addr, by_addr[1:] + [None]):
            end = b[3] if b else self.base + self.total
            a[4] = end - a[3]
        return out

    def bitmaps(self, tag):
        index, group, name, va, size = tag
        o = self.at(va, 0xA4)
        if o is None:
            return []
        usage = be32(self.t, o)
        max_res = struct.unpack_from(">h", self.t, o + 0x12)[0]
        count, addr = struct.unpack_from(">iI", self.t, o + 0x60)
        hw_count = struct.unpack_from(">i", self.t, o + 0x8C)[0]
        bo = self.at(addr, count * 48) if count > 0 else None
        rows = []
        for k in range(count if bo is not None else 0):
            b = bo + k * 48
            w, hgt = struct.unpack_from(">hh", self.t, b + 4)
            depth = struct.unpack_from(">b", self.t, b + 8)[0]
            btype, fmt = struct.unpack_from(">hh", self.t, b + 0xA)
            flags = struct.unpack_from(">H", self.t, b + 0xE)[0]
            mips = struct.unpack_from(">b", self.t, b + 0x14)[0]
            pix_size = struct.unpack_from(">i", self.t, b + 0x1C)[0]
            hi_size = struct.unpack_from(">i", self.t, b + 0x24)[0]
            faces = 6 if btype == 2 else 1
            d = max(1, depth) if btype in (1, 3) else 1
            levels = max(0, mips) + 1
            native = image_bytes(w, hgt, d, fmt, levels, faces)
            caps = []
            for cap in CAPS:
                cw, ch, cd, cl = capped(w, hgt, d, levels, cap)
                caps.append(image_bytes(cw, ch, cd, fmt, cl, faces))
            rows.append(dict(tag=name, image=k, usage=usage, max_res=max_res, type=TYPES.get(btype, btype),
                             format=FORMATS.get(fmt, (str(fmt),))[0], width=w, height=hgt, depth=d, mips=levels,
                             flags=flags, native=native, stored=pix_size + hi_size,
                             **{f"cap{c}": v for c, v in zip(CAPS, caps)}, hw_textures=hw_count))
        return rows


def kb(n):
    return f"{n / 1024:,.0f} KB" if n < 2 ** 20 else f"{n / 2 ** 20:,.2f} MB"


def main():
    iso, map_name = sys.argv[1], sys.argv[2]
    out_dir = sys.argv[3] if len(sys.argv) > 3 else "."
    os.makedirs(out_dir, exist_ok=True)
    with open(iso, "rb") as f:
        _, files = iso_get.entries(f)
        hit = [e for e in files if e[0].lower() == f"maps/{map_name.lower()}.map"]
        if not hit:
            sys.exit(f"no maps/{map_name}.map on the disc")
        m = Map(f, hit[0][1], hit[0][2])
        tags = m.tags()
        groups = defaultdict(lambda: [0, 0])
        for t in tags:
            groups[t[1]][0] += 1
            groups[t[1]][1] += t[4]
        with open(os.path.join(out_dir, f"{map_name}_groups.csv"), "w", newline="") as o:
            w = csv.writer(o)
            w.writerow(["group", "tags", "bytes"])
            for g, (c, s) in sorted(groups.items(), key=lambda kv: -kv[1][1]):
                w.writerow([g, c, s])
        with open(os.path.join(out_dir, f"{map_name}_tags.csv"), "w", newline="") as o:
            w = csv.writer(o)
            w.writerow(["index", "group", "name", "address", "bytes"])
            for t in sorted(tags, key=lambda t: -t[4]):
                w.writerow([t[0], t[1], t[2], f"{t[3]:#010x}", t[4]])
        rows = []
        for t in tags:
            if t[1] == "bitm":
                rows.extend(m.bitmaps(t))
        if rows:
            with open(os.path.join(out_dir, f"{map_name}_bitmaps.csv"), "w", newline="") as o:
                w = csv.DictWriter(o, fieldnames=list(rows[0].keys()))
                w.writeheader()
                for r in sorted(rows, key=lambda r: -r["native"]):
                    w.writerow(r)

        total = sum(t[4] for t in tags)
        print(f"== {map_name}: {len(tags)} tags, {kb(total)} resident (header total_tags_size {kb(m.total)}), "
              f"{len(m.names)} names")
        print(f"{'group':6} {'tags':>6} {'resident':>12} {'share':>6}")
        for g, (c, s) in sorted(groups.items(), key=lambda kv: -kv[1][1])[:30]:
            print(f"{g:6} {c:6d} {kb(s):>12} {100 * s / total:5.1f}%")
        if rows:
            nat = sum(r["native"] for r in rows)
            print(f"\n== textures: {len({r['tag'] for r in rows})} bitmap tags, {len(rows)} images, "
                  f"{kb(nat)} at native size (all mips), stored {kb(sum(r['stored'] for r in rows))}")
            for c in CAPS:
                s = sum(r[f"cap{c}"] for r in rows)
                print(f"   largest side capped at {c:4d}: {kb(s):>10}  ({100 * s / nat:4.1f}%)")
            print("\n   by largest side:")
            buckets = defaultdict(lambda: [0, 0])
            for r in rows:
                side = max(r["width"], r["height"])
                b = 1
                while b < side:
                    b *= 2
                buckets[b][0] += 1
                buckets[b][1] += r["native"]
            for b in sorted(buckets):
                print(f"   {b:5d}: {buckets[b][0]:5d} images {kb(buckets[b][1]):>10}")
            print("\n   by format:")
            fmts = defaultdict(lambda: [0, 0])
            for r in rows:
                fmts[r["format"]][0] += 1
                fmts[r["format"]][1] += r["native"]
            for k, (c, s) in sorted(fmts.items(), key=lambda kv: -kv[1][1]):
                print(f"   {k:16} {c:5d} images {kb(s):>10}")
            print("\n   by type:")
            types = defaultdict(lambda: [0, 0])
            for r in rows:
                types[r["type"]][0] += 1
                types[r["type"]][1] += r["native"]
            for k, (c, s) in sorted(types.items(), key=lambda kv: -kv[1][1]):
                print(f"   {k:6} {c:5d} images {kb(s):>10}")
            print("\n   largest 25:")
            for r in sorted(rows, key=lambda r: -r["native"])[:25]:
                print(f"   {kb(r['native']):>10}  {r['width']:4d}x{r['height']:<4d} {r['type']:4} {r['format']:12} "
                      f"mips {r['mips']:2d}  {r['tag']}")


if __name__ == "__main__":
    main()
