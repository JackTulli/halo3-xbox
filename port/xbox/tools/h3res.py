#!/usr/bin/env python3
"""What a Halo 3 map's required resources are: the pages the game must have in memory before
the map starts (the console's log calls their total "bytes necessary"), by kind and by tag.

    h3res.py <file.map> [--top N] [--csv out.csv]

Layouts from the decompiled game (include/cache/cache_file_resource_gestalt.h) and, for the
page, size and segment records the game's headers leave untyped, from their use in
tu/blamlibxbox/cache_file_tag_resource_runtime.cpp:
  'zone' s_cache_file_resource_gestalt: resource types +0x04 (0x1c each), the layout table
         +0x1c, resources +0x58 (0x40 each), zone manifests +0x64.. (0x78 each)
  'play' the layout table alone, when the map has one: codecs, shared files (0x108),
         pages (0x58), sizes (0x10), segments (0x10)
  page     +0x04 shared file index, +0x08 file offset, +0x0c compressed, +0x10 uncompressed
  segment  primary page, secondary page (shorts), their offsets (longs), their size indices
           (-1 for most: a part then runs to the next part's offset on its page)
  resource owner tag (group +0, index +0x0c), type +0x12, segment +0x22
  manifest required / unused / optional / streamed bit vectors (one bit a resource)
A resource's primary part is what must be resident; its secondary part (the top mip levels,
mostly) is optional and is what the game asks for as "more wanted".
"""

import argparse
import csv
import os
import struct
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from h3tags import Map  # noqa: E402

MANIFEST_BLOCKS = [
    (0x64, "designer zones"), (0x70, "global"), (0x7C, "unattached"), (0x88, "optional"),
    (0x94, "disc forbidden"), (0xA0, "disc always streaming"), (0xAC, "structure BSPs"),
    (0xB8, "structure BSPs (alternate)"), (0xC4, "designer zones (b)"), (0xD0, "cinematic zones"),
    (0xDC, "zone sets, zones only"), (0xE8, "zone sets, expected"), (0xF4, "zone sets, fully populated"),
]
GROUP_NAMES = {
    "bitm": "textures", "mode": "model geometry", "pmdf": "particle model geometry", "sbsp": "level (BSP) geometry and collision",
    "sLdT": "level lightmaps", "Lbsp": "level lightmap geometry", "jmad": "animations", "snd!": "sounds",
    "bink": "videos", "scnr": "scenario",
}


def kb(n):
    return f"{n / 1024:9.0f} KB"


def mb(n):
    return f"{n / 1048576:6.2f} MB"


class Resources:
    def __init__(self, m):
        self.m = m
        t = m.t
        self.tags = m.tags()
        self.by_index = {e[0]: e for e in self.tags}
        zone = next((e for e in self.tags if e[1] == "zone"), None)
        play = next((e for e in self.tags if e[1] == "play"), None)
        if not zone:
            sys.exit("no 'zone' tag in this map")
        self.z = m.at(zone[3], 0x100)
        layout = m.at(play[3], 0x3C) if play else self.z + 0x1C
        self.has_play = bool(play)
        self.types = self.block(self.z + 0x04, 0x1C)
        self.shared = self.block(layout + 0x0C, 0x108)
        self.pages = self.block(layout + 0x18, 0x58)
        self.sizes = self.block(layout + 0x24, 0x10)
        self.segments = self.block(layout + 0x30, 0x10)
        self.resources = self.block(self.z + 0x58, 0x40)
        self.t = t
        # where every part starts on its page: a part runs to the next one (the size table has
        # records only for parts that are split, 70 of the main menu's 820 segments)
        starts = defaultdict(set)
        scount, sat, ssize = self.segments
        for i in range(scount):
            pp, sp, po, so = struct.unpack_from(">hhii", t, sat + i * ssize)
            if pp >= 0 and po >= 0:
                starts[pp].add(po)
            if sp >= 0 and so >= 0:
                starts[sp].add(so)
        self.starts = {page: sorted(offsets) for page, offsets in starts.items()}

    def part(self, page, offset):
        if page < 0 or offset < 0 or page not in self.starts:
            return 0
        offsets = self.starts[page]
        at = offsets.index(offset)
        end = offsets[at + 1] if at + 1 < len(offsets) else self.page(page)[3]
        return max(0, end - offset)

    def block(self, o, size):
        count, addr = struct.unpack_from(">iI", self.m.t, o)
        if count <= 0:
            return (0, 0, size)
        at = self.m.at(addr, count * size)
        if at is None:
            sys.exit(f"a block at {addr:08x} ({count} x {size:#x}) is outside the tag section")
        return (count, at, size)

    def shared_name(self, index):
        count, at, size = self.shared
        if index < 0 or index >= count:
            return "this map"
        raw = self.t[at + index * size: at + index * size + 256]
        return raw.split(b"\0")[0].decode("latin-1").replace("\\", "/").split("/")[-1]

    def page(self, index):
        count, at, size = self.pages
        if index < 0 or index >= count:
            return None
        o = at + index * size
        shared, = struct.unpack_from(">h", self.t, o + 4)
        offset, compressed, uncompressed = struct.unpack_from(">iii", self.t, o + 8)
        return shared, offset, compressed, uncompressed

    def size(self, index):
        count, at, size = self.sizes
        if index < 0 or index >= count:
            return 0
        return struct.unpack_from(">i", self.t, at + index * size)[0]

    def resource(self, index):
        count, at, size = self.resources
        o = at + index * size
        group = self.t[o:o + 4].decode("latin-1")
        owner, = struct.unpack_from(">I", self.t, o + 0x0C)
        kind, = struct.unpack_from(">b", self.t, o + 0x12)
        control, = struct.unpack_from(">i", self.t, o + 0x18)
        segment, = struct.unpack_from(">h", self.t, o + 0x22)
        primary_page = secondary_page = -1
        primary = secondary = 0
        scount, sat, ssize = self.segments
        if 0 <= segment < scount:
            so = sat + segment * ssize
            primary_page, secondary_page, p_offset, s_offset, p_size, s_size = struct.unpack_from(">hhiihh", self.t, so)
            primary = self.part(primary_page, p_offset)
            secondary = self.part(secondary_page, s_offset)
        return {"group": group, "owner": owner, "kind": kind, "control": control, "primary_page": primary_page,
                "secondary_page": secondary_page, "primary": primary, "secondary": secondary}

    def manifests(self, offset):
        count, at, size = self.block(self.z + offset, 0x78)
        out = []
        for i in range(count):
            o = at + i * size
            sets = []
            for k in range(4):
                wc, wat, _ = self.block(o + k * 12, 4)
                words = struct.unpack_from(f">{wc}I", self.t, wat) if wc else ()
                sets.append({b * 32 + bit for b, w in enumerate(words) if w for bit in range(32) if w >> bit & 1})
            usage = struct.unpack_from(">5I", self.t, o + 0x30)
            out.append({"required": sets[0], "unused": sets[1], "optional": sets[2], "streamed": sets[3], "usage": usage})
        return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("map")
    parser.add_argument("--top", type=int, default=25)
    parser.add_argument("--csv")
    args = parser.parse_args()
    with open(args.map, "rb") as f:
        m = Map(f, 0, os.path.getsize(args.map))
        r = Resources(m)
    count = r.resources[0]
    print(f"{os.path.basename(args.map)}: {count} resources, {r.pages[0]} pages, {r.segments[0]} segments, "
          f"{r.shared[0]} shared files ({', '.join(r.shared_name(i) for i in range(r.shared[0]))}); "
          f"layout table in {'its own tag' if r.has_play else 'the zone tag'}")
    everything = [r.resource(i) for i in range(count)]

    print("\nzone manifests (resources required / optional / streamed; the cache builder's own figures):")
    required = set()
    for offset, label in MANIFEST_BLOCKS:
        for i, man in enumerate(r.manifests(offset)):
            if not (man["required"] or man["optional"] or man["streamed"]):
                continue
            u = man["usage"]
            print(f"  {label} {i}: {len(man['required'])} / {len(man['optional'])} / {len(man['streamed'])}; "
                  f"required pageable {kb(u[0])}, deferred {kb(u[1])}, optional {kb(u[2])}, streamed {kb(u[3])}")
            # what the menu's one zone set needs: everything any of its zones requires
            if label in ("global", "structure BSPs", "designer zones", "cinematic zones", "zone sets, zones only",
                         "zone sets, expected", "zone sets, fully populated"):
                required |= man["required"]
    required = {i for i in required if i < count}

    def pages_total(indices, key):
        pages = {everything[i][key] for i in indices if everything[i][key] >= 0}
        plain = rounded = 0
        by_file = defaultdict(int)
        for p in pages:
            shared, _, compressed, uncompressed = r.page(p)
            plain += uncompressed
            rounded += (uncompressed + 0xFFF) & ~0xFFF
            by_file[r.shared_name(shared)] += uncompressed
        return len(pages), plain, rounded, by_file

    n, plain, rounded, by_file = pages_total(required, "primary_page")
    print(f"\nREQUIRED: {len(required)} of {count} resources, on {n} pages: {plain} bytes ({mb(plain)}), "
          f"{rounded} bytes rounded to 4 KB a page ({rounded:#010x})")
    for name, size in sorted(by_file.items(), key=lambda e: -e[1]):
        print(f"  pages read from {name}: {mb(size)}")
    n2, plain2, rounded2, _ = pages_total(required, "secondary_page")
    print(f"their secondary (optional) pages: {n2} pages, {mb(plain2)}")

    by_group = defaultdict(lambda: [0, 0, 0, 0])
    for i in required:
        e = everything[i]
        g = by_group[e["group"]]
        g[0] += 1
        g[1] += e["primary"]
        g[2] += e["secondary"]
        g[3] += max(0, e["control"])
    listed = sum(g[1] for g in by_group.values())
    print(f"\nby kind (the resources' own primary sizes; the pages hold {mb(plain - listed)} more: "
          f"resources nothing requires that share a page, and padding):")
    print(f"  {'kind':<38} {'count':>6} {'primary':>10} {'share':>6} {'optional':>10}")
    for group, g in sorted(by_group.items(), key=lambda e: -e[1][1]):
        label = f"{GROUP_NAMES.get(group, '?')} ({group})"
        print(f"  {label:<38} {g[0]:>6} {mb(g[1]):>10} {100 * g[1] / max(1, listed):5.1f}% {mb(g[2]):>10}")
    print(f"  {'total':<38} {len(required):>6} {mb(listed):>10} {'':>6} {mb(sum(g[2] for g in by_group.values())):>10}")

    # the largest, and textures by folder
    rows = []
    for i in required:
        e = everything[i]
        tag = r.by_index.get(e["owner"] & 0xFFFF)
        rows.append((e["primary"], e["secondary"], e["group"], tag[2] if tag else f"tag {e['owner']:08x}", i))
    rows.sort(reverse=True)
    print(f"\nthe {args.top} largest required resources:")
    for primary, secondary, group, name, i in rows[:args.top]:
        print(f"  {kb(primary)} (+{kb(secondary).strip()} optional) {group} {name}")
    for group in ("bitm", "mode", "sbsp", "jmad"):
        folders = defaultdict(lambda: [0, 0])
        for primary, secondary, g, name, i in rows:
            if g == group:
                key = "/".join(name.replace("\\", "/").split("/")[:3])
                folders[key][0] += primary
                folders[key][1] += 1
        if folders:
            print(f"\n{GROUP_NAMES.get(group, group)} by folder:")
            for key, (size, n) in sorted(folders.items(), key=lambda e: -e[1][0])[:14]:
                print(f"  {kb(size)} in {n:4d}  {key}")
    if args.csv:
        with open(args.csv, "w", newline="") as out:
            w = csv.writer(out)
            w.writerow(["resource", "group", "tag", "primary", "secondary"])
            for primary, secondary, group, name, i in rows:
                w.writerow([i, group, name, primary, secondary])


if __name__ == "__main__":
    main()
