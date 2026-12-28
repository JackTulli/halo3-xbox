#!/usr/bin/env python3
"""Checks a map written by h3x_resources.py against the retail map it was made from.

    h3x_verify.py <retail.map> <converted.map> [--maps-dir DIR] [--xex default.xex --pe default.pe]
                  [--walk KB]

It reads both maps with the older tools' readers (h3tags.Map, h3res.Resources), not with the
converter's, and checks, for a repacked (stage 1) map:

  1. the file: the header's size, sections and offsets agree with the file; it is within the
     size the game accepts for its kind; the debug and localization sections are the retail bytes;
  2. the header differs from the retail one only in the fields the converter says it changes;
  3. the tag section differs only inside the page table, the segments and the shared file list (and
     in what the converter says it changes in the tags); no player character is left leading to a
     render model or an animation graph that --drop left without data (h3x_alias.py);
  4. the page table: every page is in this file, on 4 KB, inside the resource section, apart from
     the others; it inflates to its size; its checksum and three hashes are right; its count of
     parts is the number of segment parts that name it; compressed streams have the retail shape;
  5. EVERY part of EVERY resource: read through the new tables it is the bytes the retail tables
     give (and nothing but zero padding after them), at an alignment its type has in retail maps;
  6. what the game will count as "bytes necessary" for each zone set, before and after.
Exit status 0: all of it holds.
"""

import argparse
import os
import struct
import sys
import zlib
from collections import Counter, OrderedDict, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h3x_alias  # noqa: E402
import h3x_hash  # noqa: E402
from h3tags import Map  # noqa: E402
from h3res import Resources  # noqa: E402

DEFLATE_CODEC = bytes.fromhex("7eda2ab480cf49059343a8bda0c7b36c")
LIMITS = {0: 0x1F400000, 1: 0x9600000, 2: 0x4100000, 3: 0xBE00000, 4: 0x22600000}
# header bytes the converter rewrites: (first, end, what)
HEADER_CHANGES = [(0x08, 0x0C, "file size"), (0x142, 0x143, "has a tag resource file header"), (0x168, 0x169, "level mask"),
                  (0x16C, 0x174, "timestamp"), (0x174, 0x18C, "level timestamps"), (0x2C4, 0x2C8, "checksum of the file's body"),
                  (0x330, 0x36C, "digest"),
                  (0x46C, 0x47C, "section offsets"), (0x484, 0x48C, "resource section address and size"),
                  (0x49C, 0x2FFC, "tag resource file header")]


class Reader:
    """A map and the pages its tables name, read from wherever they are."""

    def __init__(self, path, maps_dir):
        self.path = path
        self.f = open(path, "rb")
        self.m = Map(self.f, 0, os.path.getsize(path))
        self.r = Resources(self.m)
        self.t = self.m.t
        self.maps_dir = maps_dir
        self.files = {-1: (self.f, self.m.sec_addr[1])}
        self.cache = OrderedDict()
        self.cached = 0
        codecs = struct.unpack_from(">iI", self.t, self._layout())
        co = self.m.at(codecs[1], codecs[0] * 16) if codecs[0] > 0 else 0
        self.codecs = [self.t[co + i * 16: co + i * 16 + 16] for i in range(max(0, codecs[0]))]

    def _layout(self):
        play = next((e for e in self.r.tags if e[1] == "play"), None)
        return self.m.at(play[3], 0x3C) if play else self.r.z + 0x1C

    def page(self, index):
        count, at, size = self.r.pages
        o = at + index * size
        salt, flags, codec, shared, global_index, offset, compressed, unc = struct.unpack_from(">hBbhhiii", self.t, o)
        parts, size_record = struct.unpack_from(">Hh", self.t, o + 0x54)
        return dict(salt=salt, flags=flags, codec=codec, shared=shared, global_index=global_index, offset=offset,
                    compressed=compressed, size=unc, record=self.t[o + 0x14:o + 0x54], parts=parts, size_record=size_record)

    def file(self, shared):
        if shared not in self.files:
            count, at, size = self.r.shared
            o = at + shared * size
            name = self.t[o:o + 256].split(b"\0")[0].decode("latin-1").replace("\\", "/").split("/")[-1].lower()
            flags, extra = struct.unpack_from(">Hi", self.t, o + 258)
            path = os.path.join(self.maps_dir, name)
            if os.path.samefile(path, self.path):
                self.files[shared] = self.files[-1] if flags & 1 else (self.f, extra)
            else:
                f = open(path, "rb")
                f.seek(0x46C)
                delta = struct.unpack(">4i", f.read(16))[1]
                self.files[shared] = (f, delta if flags & 1 else extra)
        return self.files[shared]

    def raw_page(self, index):
        page = self.page(index)
        f, base = self.file(page["shared"])
        f.seek(base + page["offset"])
        return page, f.read(page["compressed"])

    def page_data(self, index):
        if index in self.cache:
            self.cache.move_to_end(index)
            return self.cache[index]
        page, raw = self.raw_page(index)
        if page["size"] == 0:
            data = b""
        elif page["codec"] == -1:
            data = raw
        elif self.codecs[page["codec"]] == DEFLATE_CODEC:
            d = zlib.decompressobj(-15)
            data = d.decompress(raw)
            if d.unused_data or not d.eof:
                raise ValueError(f"page {index}: its deflate stream does not end with its compressed size")
        else:
            raise ValueError(f"page {index}: unknown codec")
        if len(data) != page["size"]:
            raise ValueError(f"page {index}: {len(data)} bytes, its record says {page['size']}")
        self.cache[index] = data
        self.cached += len(data)
        while self.cached > 700 << 20 and len(self.cache) > 1:
            _, old = self.cache.popitem(last=False)
            self.cached -= len(old)
        return data

    def segments(self):
        count, at, size = self.r.segments
        return [struct.unpack_from(">hhiihh", self.t, at + i * size) for i in range(count)]

    def size_total(self, index):
        count, at, size = self.r.sizes
        return struct.unpack_from(">i", self.t, at + index * size)[0]

    def part_lengths(self):
        """(segment, tier) -> (page, offset, length, size record) by this map's own tables."""
        segments = self.segments()
        starts = defaultdict(set)
        for pp, sp, po, so, ps, ss in segments:
            if pp >= 0:
                starts[pp].add(po)
            if sp >= 0:
                starts[sp].add(so)
        ends = {page: sorted(offsets) + [self.page(page)["size"]] for page, offsets in starts.items()}
        out = {}
        for i, (pp, sp, po, so, ps, ss) in enumerate(segments):
            for tier, page, offset, record in ((0, pp, po, ps), (1, sp, so, ss)):
                if page < 0:
                    out[(i, tier)] = (page, offset, 0, record)
                elif record >= 0:
                    out[(i, tier)] = (page, offset, self.size_total(record), record)
                else:
                    offsets = ends[page]
                    out[(i, tier)] = (page, offset, offsets[offsets.index(offset) + 1] - offset, record)
        return out

    def resources(self):
        count, at, size = self.r.resources
        out = []
        for i in range(count):
            o = at + i * size
            salt, kind = struct.unpack_from(">hb", self.t, o + 0x10)
            flags, segment = struct.unpack_from(">Hh", self.t, o + 0x20)
            out.append((salt, kind, flags, segment, self.t[o:o + 4].decode("latin-1")))
        return out

    def fixups(self, index):
        """A resource's fixups: (offset in its control data, type, target) with type 1 control data, 2 primary part,
        3 secondary part (tag_resource_fixup_cache_data_references)."""
        count, at, size = self.r.resources
        fixup_count, address = struct.unpack_from(">iI", self.t, at + index * size + 0x28)
        if fixup_count <= 0:
            return []
        fo = self.m.at(address, fixup_count * 8)
        out = []
        for k in range(fixup_count):
            where, value = struct.unpack_from(">II", self.t, fo + k * 8)
            out.append((where, value >> 29, value & 0x1FFFFFFF))
        return out

    def necessary(self):
        """Per zone set: resources required, their primary pages, the pages' bytes rounded to 4 KB each."""
        resources = self.resources()
        segments = self.segments()
        always = set()
        for man in self.r.manifests(0x70):
            always |= man["required"]
        out = []
        for man in self.r.manifests(0xDC):
            required = {i for i in man["required"] | always if i < len(resources)}
            pages = set()
            for i in required:
                salt, kind, flags, segment, group = resources[i]
                if salt != -1 and 0 <= segment < len(segments) and segments[segment][0] >= 0:
                    pages.add(segments[segment][0])
            out.append((len(required), len(pages), sum((self.page(p)["size"] + 0xFFF) & ~0xFFF for p in pages)))
        return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("retail")
    parser.add_argument("converted")
    parser.add_argument("--maps-dir")
    parser.add_argument("--xex")
    parser.add_argument("--pe")
    parser.add_argument("--salt-file")
    parser.add_argument("--walk", type=int, default=600, help="KB of compressed pages whose deflate blocks are walked (slow)")
    args = parser.parse_args()
    maps_dir = args.maps_dir or os.path.dirname(os.path.abspath(args.retail))
    try:
        salt = h3x_hash.find_salt(args.xex, args.pe, args.salt_file, near=(maps_dir,))
    except h3x_hash.HashError as error:
        sys.exit(f"h3x_verify: {error}")
    old = Reader(args.retail, maps_dir)
    new = Reader(args.converted, os.path.dirname(os.path.abspath(args.converted)))
    failures = []

    def check(ok, text):
        print(("ok    " if ok else "FAIL  ") + text)
        if not ok:
            failures.append(text)

    # 1. the file
    h, oh = new.m.h, old.m.h
    size = os.path.getsize(args.converted)
    deltas = struct.unpack_from(">4i", h, 0x46C)
    sections = [struct.unpack_from(">II", h, 0x47C + i * 8) for i in range(4)]
    old_deltas = struct.unpack_from(">4i", oh, 0x46C)
    old_sections = [struct.unpack_from(">II", oh, 0x47C + i * 8) for i in range(4)]
    ranges = sorted((sections[i][0] + deltas[i], sections[i][1], i) for i in range(4) if sections[i][1])
    position = 0x3000
    contiguous = True
    for start, length, i in ranges:
        contiguous &= start == position
        position += length
    check(contiguous and position == size == struct.unpack_from(">i", h, 8)[0],
          f"the sections follow the header without gaps and end with the file ({size} bytes, as the header says)")
    scenario_type = struct.unpack_from(">h", h, 0x13C)[0]
    limit = LIMITS.get(scenario_type, 0)
    check(size <= limit, f"the file is within what the game takes for scenario type {scenario_type}: {size} of {limit} bytes "
          f"({size / 1048576:.1f} of {limit / 1048576:.1f} MB)")
    check(size % 0x1000 == 0 and all(start % 0x1000 == 0 for start, _, _ in ranges), "the file and its sections are on 4 KB")
    retail_sum, retail_stated = h3x_hash.file_body_checksum(old.f), struct.unpack_from(">I", oh, 0x2C4)[0]
    check(retail_sum == retail_stated and old.m.base + len(old.t) == 0xBFC00000,
          f"the retail map is one: its body has the checksum its header states ({retail_stated:08x}) and its tags end at "
          f"{old.m.base + len(old.t):08x}, where the game's tag memory ends")
    body_sum, stated = h3x_hash.file_body_checksum(new.f), struct.unpack_from(">I", h, 0x2C4)[0]
    check(body_sum == stated, f"the header's checksum of everything after it is right ({stated:08x}): the game checks it when "
          "it has copied the map to the hard disk")
    same = True
    for i in (0, 3):
        same &= sections[i] == old_sections[i]
        if sections[i][1]:
            old.f.seek(old_sections[i][0] + old_deltas[i])
            new.f.seek(sections[i][0] + deltas[i])
            same &= old.f.read(old_sections[i][1]) == new.f.read(sections[i][1])
    check(same, "the debug section (string ids, tag names) and the localization section are the retail bytes")
    check(sections[2] == old_sections[2] and len(new.t) == len(old.t) and new.m.base == old.m.base
          and struct.unpack_from(">III", h, 0x10) == struct.unpack_from(">III", oh, 0x10),
          "the tag section has its retail address, size and place in memory")

    # 2. the header
    allowed = bytearray(0x3000)
    for first, end, _ in HEADER_CHANGES:
        allowed[first:end] = b"\1" * (end - first)
    stray = [o for o in range(0x3000) if h[o] != oh[o] and not allowed[o]]
    check(not stray, "the header differs from the retail one only where the converter rewrites it"
          + (f" (first other byte at {stray[0]:#x})" if stray else ""))
    changed = [what for first, end, what in HEADER_CHANGES if h[first:end] != oh[first:end]]
    print("      changed: " + ", ".join(changed))
    # (0x2FB0: a 64 MB level drawn from copies, h3x_resources.py COPIES_AT)
    check(h[0x142] == 0 and h[0x168] == 0 and not any(h[0x49C:0x2FB0]) and not any(h[0x2FB8:0x2FBC]) and
          (h[0x2FB0:0x2FB4] == b"H3XG" or not any(h[0x2FB0:0x2FB8])),
          "no tag resource file header, no level mask: the map names no other file")
    check(h[0x330:0x36C] != oh[0x330:0x36C] and h[0x16C:0x174] != oh[0x16C:0x174],
          "digest and timestamp are new (a cached copy of the retail map cannot pass for this one)")
    check(h[0x2FBC:0x2FFC] == b"H3XD" + oh[0x330:0x36C],
          "the retail digest is kept at +0x2fbc (what the console sends its peers: h3x_resources.py RETAIL_DIGEST_AT)")

    # 3. the tags
    lo = old._layout()
    count_old, at_old, _ = old.r.pages
    allowed = bytearray(len(old.t))

    def allow(first, length):
        allowed[first:first + length] = b"\1" * length
    allow(at_old, count_old * 0x58)
    allow(old.r.segments[1], old.r.segments[0] * 0x10)
    if old.r.shared[0]:
        allow(old.r.shared[1], old.r.shared[0] * 0x108)
    allow(lo + 0x0C, 8)    # shared files: count, address
    allow(lo + 0x18, 4)    # pages: count
    ot, nt = old.t, new.t

    # 3a. textures that were cut down (stage 2a): the resources of the texture type whose control data changed.
    # What may differ for each is listed here; what the new texels are is h3x_texcheck.py's to check.
    TEXTURE = bytes.fromhex("a9542662c80b42ab89c0049af33bff9c")
    type_count, type_at, type_size = old.r.types
    PAIR = bytes.fromhex("1d36b11d7c714d249edae21fa0629172")
    texture_kinds = {k: ot[type_at + k * type_size:type_at + k * type_size + 16] == PAIR for k in range(type_count)
                     if ot[type_at + k * type_size:type_at + k * type_size + 16] in (TEXTURE, PAIR)}
    info_size, _, _, info_address, _ = struct.unpack_from(">iIIII", ot, old.r.z + 0x13C)
    info_at = old.m.at(info_address, info_size) if info_size > 0 else 0
    res_count, res_at, res_size = old.r.resources
    cut = {}            # resource -> segment
    cut_ok = True
    cut_notes = []
    console_layout = False      # some texture carries the mark of the console's own layout (h3x_native.py)
    for index in range(res_count):
        o = res_at + index * res_size
        resource_salt, kind = struct.unpack_from(">hb", ot, o + 0x10)
        if resource_salt == -1 or kind not in texture_kinds:
            continue
        control_offset, control_size = struct.unpack_from(">ii", ot, o + 0x14)
        c = info_at + control_offset
        if ot[c:c + control_size] == nt[c:c + control_size]:
            continue
        flags, segment = struct.unpack_from(">Hh", ot, o + 0x20)
        cut[index] = segment
        pair = texture_kinds[kind]
        formats = (0x28, 0x34) if pair else (0x28,)     # an interleaved pair describes two textures
        # (the console's layout: not tiled, no byte order, the number format bit set)
        word = struct.unpack_from(">I", nt, c + 0x30)[0]
        console_layout = console_layout or (not pair and not (word >> 8) & 1 and not (word >> 6) & 3 and bool((word >> 17) & 1))
        for first, length in ((0, 4), (0x14, 4)) + tuple((f + d, n) for f in formats for d, n in ((0, 8), (8, 4))):
            allow(c + first, length)
        allow(o + 0x1C, 6)      # the secondary part's fix-ups, flags
        allow(o + 0x28, 8)      # fix-ups: count, address
        # the bitmap tag: bitmap_data of the image this resource is
        owner_tag = old.r.by_index.get(struct.unpack_from(">I", ot, o + 0x0C)[0] & 0xFFFF)
        found = False
        if owner_tag and owner_tag[1] == "bitm":
            g = old.m.at(owner_tag[3], 0xA4)
            image_count, images = struct.unpack_from(">iI", ot, g + 0x60)
            handle_count, handles = struct.unpack_from(">iI", ot, g + (0x98 if pair else 0x8C))
            for image in range(image_count):
                b = old.m.at(images, image_count * 48) + image * 48
                # a lone texture's resource is its image's; a pair's is the one its two images name by index
                interleaved = bool(ot[b + 9] & 0x40)
                which, member = (ot[b + 0x16], ot[b + 0x17]) if interleaved else (image, 0)
                if interleaved == pair and which < handle_count and \
                        struct.unpack_from(">I", ot, old.m.at(handles, handle_count * 8) + which * 8)[0] & 0xFFFF == index:
                    allow(b + 4, 5)        # width, height; depth and type when a lightmap array becomes one 2D texture
                    allow(b + 0xA, 2)
                    allow(b + 0x14, 1)
                    found = True
                    # the tag must say what the resource says, or keep its size (an interface bitmap)
                    f = c + formats[member if pair and member < 2 else 0]
                    nw, nh, nlevels = struct.unpack_from(">hh", nt, f) + (nt[f + 5],)
                    if nt[b + 0x14] not in (nlevels - 1, ot[b + 0x14]) or struct.unpack_from(">hh", nt, b + 4) not in (
                            (nw, nh), struct.unpack_from(">hh", ot, b + 4)):
                        cut_ok = False
                        cut_notes.append(f"resource {index}: bitmap_data and the resource disagree")
        if not found:
            cut_ok = False
            cut_notes.append(f"resource {index}: its bitmap_data was not found")
        new_primary, new_secondary = struct.unpack_from(">i", nt, c)[0], struct.unpack_from(">i", nt, c + 0x14)[0]
        new_flags = struct.unpack_from(">H", nt, o + 0x20)[0]
        if new_secondary != 0 or any(nt[c + f + 7] for f in formats) or new_flags != flags & ~2 or new_primary <= 0 or \
                new.fixups(index) != [(0x0C, 2, 0), (0x40 if pair else 0x34, 1, 0)] or \
                struct.unpack_from(">i", nt, o + 0x1C)[0] != -1:
            cut_ok = False
            cut_notes.append(f"resource {index}: not the record of a texture with one part")
    # a terrain material ('rmtr') drawn through a composite (h3x_terrain.py): its texture entries' references and
    # its real constants; the scenario's flocks count (--drop-flocks)
    for entry in old.r.tags:
        if entry[1] == "rmtr":
            base = old.m.at(entry[3], 0x34)
            post_count, post = struct.unpack_from(">iI", ot, base + 0x28)
            if post_count > 0:
                at = old.m.at(post, 0x84)
                allow(at + 0x74, 12)    # the queries (which entries are the diffuse maps)
                for field, size, first, length in ((0x10, 0x18, 12, 6), (0x1C, 0x10, 0, 0x10)):
                    block_count, block = struct.unpack_from(">iI", ot, at + field)
                    for k in range(max(0, block_count)):
                        allow(old.m.at(block, block_count * size) + k * size + first, length)
        elif entry[1] == "scnr":
            allow(old.m.at(entry[3], 0x640) + 0x60C, 4)
            # --unplace: the palette index (the first short) of the placements of scenery, bipeds, weapons and
            # machines (h3x_resources.PLACEMENTS)
            for placed_at, size in ((0xBC, 0xB4), (0xD4, 0x74), (0x11C, 0xA8), (0x140, 0xA8)):
                placed_count, placed = struct.unpack_from(">iI", ot, old.m.at(entry[3], 0x640) + placed_at)
                for k in range(max(0, placed_count)):
                    allow(old.m.at(placed, placed_count * size) + k * size, 2)
    # the baked lightmap's scale: coefficients_map_scale[0] of every lightmap of the 'sLdT' tags
    for entry in old.r.tags:
        if entry[1] == "sLdT":
            d = old.m.at(entry[3], 0x58)
            lightmap_count, lightmaps = struct.unpack_from(">iI", ot, d + 4)
            for k in range(max(0, lightmap_count)):
                allow(old.m.at(lightmaps, lightmap_count * 0x1B4) + k * 0x1B4 + 8, 0x1C)    # scale[0], scale[1]
    # 3b. render geometry whose vertex data was stripped (h3x_geometry.py): the resources of the type the models'
    # geometry has whose control data changed. Their descriptors, their fix-up lists (shared between resources) and
    # their parts are h3x_geometry_check.py's to check.
    geometry_kinds = set()
    for index in range(res_count):
        o = res_at + index * res_size
        if ot[o:o + 4] == b"mode" and struct.unpack_from(">h", ot, o + 0x10)[0] != -1:
            geometry_kinds.add(struct.unpack_from(">b", ot, o + 0x12)[0])
    stripped = {}
    # (the geometry of a baked lightmap has its per-vertex lighting rewritten: h3x_lightmap.py)
    for entry in old.r.tags:
        if entry[1] == "sLdT":
            d = old.m.at(entry[3], 0x58)
            lightmap_count, lightmaps = struct.unpack_from(">iI", ot, d + 4)
            for k in range(max(0, lightmap_count)):
                o = old.m.at(lightmaps, lightmap_count * 0x1B4) + k * 0x1B4
                handle = struct.unpack_from(">I", ot, o + 0x130 + 0x7C)[0]
                if handle != 0xFFFFFFFF and ot[o + 8:o + 12] != nt[o + 8:o + 12]:
                    stripped[handle & 0xFFFF] = struct.unpack_from(">h", ot, res_at + (handle & 0xFFFF) * res_size + 0x22)[0]
    for index in range(res_count):
        o = res_at + index * res_size
        resource_salt, kind = struct.unpack_from(">hb", ot, o + 0x10)
        if resource_salt == -1 or kind not in geometry_kinds:
            continue
        control_offset, control_size = struct.unpack_from(">ii", ot, o + 0x14)
        c = info_at + control_offset
        if ot[c:c + control_size] != nt[c:c + control_size]:
            stripped[index] = struct.unpack_from(">h", ot, o + 0x22)[0]
    stripped = {index: segment for index, segment in stripped.items() if segment >= 0}
    if stripped:
        for index in range(res_count):
            o = res_at + index * res_size
            resource_salt, kind = struct.unpack_from(">hb", ot, o + 0x10)
            if resource_salt == -1 or kind not in geometry_kinds:
                continue
            control_offset, control_size = struct.unpack_from(">ii", ot, o + 0x14)
            if index in stripped:
                allow(info_at + control_offset, control_size)
            fixup_count, fixup_address = struct.unpack_from(">iI", ot, o + 0x28)
            if fixup_count > 0:
                allow(old.m.at(fixup_address, fixup_count * 8), fixup_count * 8)
        print(f"      {len(stripped)} render geometry resources have new vertex buffer tables (h3x_geometry_check.py checks them)")
    # 3c. (h3_campaign.py) per-vertex lighting stripped by --geometry-light-words keeps the converter's colour: in a
    # light buffer (declaration 6) of fewer than five words a vertex, the word the renderer reads as a colour (word 1:
    # at offset 0 of a one-word vertex, at 4 of a two-word one) must be the colour h3x_lightmap.py wrote (0xFF in its
    # top byte) in every vertex. A stripped buffer that kept the packed constant term draws its instances in wrong
    # colours (a converter that passed such buffers over made Valhalla's pole red).
    light_buffers = light_vertices = 0
    light_bad = []
    new_parts = None
    for index, segment in sorted(stripped.items()):
        o = res_at + index * res_size
        control_offset, control_size = struct.unpack_from(">ii", nt, o + 0x14)
        root_word = struct.unpack_from(">I", nt, o + 0x24)[0]
        if root_word >> 29 != 1 or control_size <= 0:
            continue
        control = info_at + control_offset
        root = root_word & 0x1FFFFFFF
        fix = {where: (kind, target) for where, kind, target in new.fixups(index)}
        count = struct.unpack_from(">i", nt, control + root + 0x18)[0]
        elements = fix.get(root + 0x18 + 4)
        if count <= 0 or not elements or elements[0] != 1:
            continue
        lights = []
        for i in range(count):
            d = fix.get(elements[1] + 12 * i)
            if not d or d[0] != 1:
                continue
            vertices, declaration, stride, size = struct.unpack_from(">ihhi", nt, control + d[1])
            address = fix.get(d[1] + 8 + 12)
            if declaration == 6 and stride in (4, 8) and vertices > 0 and address and address[0] == 2:
                lights.append((address[1], vertices, stride))
        if not lights:
            continue
        if new_parts is None:
            new_parts = new.part_lengths()
        page, offset, length, _ = new_parts[(segment, 0)]
        data = new.page_data(page)[offset:offset + length] if page >= 0 else b""
        for address, vertices, stride in lights:
            light_buffers += 1
            light_vertices += vertices
            at = 0 if stride == 4 else 4
            if address + vertices * stride > len(data) or \
                    any(data[address + v * stride + at] != 0xFF for v in range(vertices)):
                light_bad.append(f"resource {index}")
    if light_buffers:
        check(not light_bad, f"{light_buffers} stripped per-vertex lighting buffers ({light_vertices} vertices): the word the "
              "renderer reads as a colour is the converter's colour in every vertex"
              + (f" (NOT SO IN {len(light_bad)}: {', '.join(light_bad[:6])})" if light_bad else ""))
    if cut:
        check(cut_ok, f"{len(cut)} texture resources were cut down: each is now one primary part (no secondary size, not split, "
              "the two fix-ups of a retail one-part texture) and its bitmap_data agrees with it")
        for note in cut_notes[:8]:
            print("      " + note)
    # 3c. the player's characters (h3x_alias.py). A render model or an animation graph "without data" is one whose
    # resource had pages in the retail map and has none here (--drop). Whatever the globals' player representations,
    # the units the retail representations name and the weapons' second first-person interfaces lead to must have
    # data: where the conversion dropped a character it must have made it a copy of one that stays, and those copies
    # are the only bytes of these tags that may differ.
    class TagView:      # what h3x_alias.py reads of a map
        def __init__(self, reader):
            self.tags, self.base, self.tags_header_va = reader.t, reader.m.base, reader.m.tags_header
            self.tag_groups = {e[0]: e[1] for e in reader.r.tags}
            self.tag_addresses = {e[0]: e[3] for e in reader.r.tags}
            self.tag_names = {e[0]: e[2] for e in reader.r.tags}
    old_view, new_view = TagView(old), TagView(new)
    old_segments, new_segments = old.segments(), new.segments()
    without_data, with_data = set(), set()
    for index, (resource_salt, kind, flags, segment, group) in enumerate(new.resources()):
        if resource_salt != -1 and 0 <= segment < len(new_segments) and group in ("mode", "jmad"):
            owner = struct.unpack_from(">I", nt, res_at + index * res_size + 0x0C)[0] & 0xFFFF
            if new_segments[segment][0] < 0 and new_segments[segment][1] < 0 \
                    and (old_segments[segment][0] >= 0 or old_segments[segment][1] >= 0):
                without_data.add(owner)
            else:
                with_data.add(owner)
    # (a graph that keeps some of its resources has data: --drop-animations takes some of the Spartan's groups)
    without_data -= with_data
    try:
        aliases = h3x_alias.allowed(old_view, new_view)
        problems = h3x_alias.check(old_view, new_view, without_data)
    except h3x_alias.AliasError as error:
        aliases, problems = [], [f"the player representations could not be read: {error}"]
    for first, length in aliases:
        allow(first, length)
    check(not problems, "every player character has a model with data: the player representations of the globals, the "
          "units the retail ones name and the weapons' second first-person interfaces lead to no render model or "
          f"animation graph without data ({len(without_data)} are without data here"
          + (f"; {len(aliases)} references are copies of a character that stays" if aliases else "") + ")")
    if problems:
        print("      WHAT TO DO: convert the map again with this version of h3x_resources.py. The fall-back for a "
              "player character that --drop took the data of is missing (--drop-alias, on by default: the Elite is "
              "then shown as the Spartan); without it a player who chose that character has no first-person arms, an "
              "unposed weapon and no body")
    for problem in problems[:10]:
        print("      " + problem)
    stray = 0
    first_stray = None
    step = 1 << 16
    for start in range(0, len(ot), step):
        if ot[start:start + step] != nt[start:start + step]:
            for o in range(start, min(start + step, len(ot))):
                if ot[o] != nt[o] and not allowed[o]:
                    stray += 1
                    if first_stray is None:
                        first_stray = o
    check(stray == 0, "the tag section differs from the retail one only in the page table, the segments and the shared file list"
          + (", and in what describes the textures that were cut down" if cut else "")
          + (f" ({stray} other bytes, the first at {first_stray:#x})" if stray else ""))
    check(new.r.shared[0] == 0, "the layout table lists no shared files")
    check(new.r.resources[0] == old.r.resources[0] and new.r.segments[0] == old.r.segments[0] and new.r.sizes[0] == old.r.sizes[0],
          f"{new.r.resources[0]} resource entries, {new.r.segments[0]} segments, {new.r.sizes[0]} size records, as before")

    # 4. the page table
    page_count = new.r.pages[0]
    check(0 < page_count <= count_old, f"{page_count} pages, in the room of the retail table's {count_old}")
    new_segments = new.segments()
    named = Counter()
    for pp, sp, po, so, ps, ss in new_segments:
        if pp >= 0:
            named[pp] += 1
        if sp >= 0:
            named[sp] += 1
    plain = hashes_ok = counts_ok = inflate_ok = True
    spans = []
    section_size = sections[1][1]
    codecs = Counter()
    total = stored = 0
    walk_left = args.walk * 1024
    walked = 0
    shapes = Counter()
    shape_ok = True
    for i in range(page_count):
        p = new.page(i)
        plain &= p["shared"] == -1 and p["flags"] in (1, 0x81) and p["global_index"] == -1 and p["size_record"] == -1
        plain &= p["salt"] == 0
        plain &= p["codec"] in (0, -1) and p["offset"] % 0x1000 == 0 and 0 <= p["offset"] <= section_size
        plain &= p["offset"] + p["compressed"] <= section_size
        plain &= (p["codec"] == 0) or p["compressed"] == p["size"]
        counts_ok &= p["parts"] == named[i]
        codecs[p["codec"]] += 1
        if p["compressed"]:
            spans.append((p["offset"], p["offset"] + p["compressed"]))
        try:
            data = new.page_data(i)
        except (ValueError, zlib.error) as error:
            inflate_ok = False
            print("      " + str(error))
            continue
        total += len(data)
        stored += p["compressed"]
        if p["record"] != h3x_hash.page_hashes(salt, data):
            hashes_ok = False
        if p["codec"] == 0 and walk_left > 0 and p["compressed"] <= 96 * 1024:
            walk_left -= p["compressed"]
            walked += 1
            _, raw = new.raw_page(i)
            blocks, used = h3x_hash.walk_blocks(raw)
            for kind, final, made in blocks[:-1]:
                shapes[("data", kind)] += 1
                shape_ok &= not final
            shape_ok &= blocks[-1] == (1, 1, 0) and used == len(raw) and sum(b[2] for b in blocks) == p["size"]
    spans.sort()
    apart = all(a[1] <= b[0] for a, b in zip(spans, spans[1:]))
    check(plain, "every page is this file's own (shared file -1), has valid-hash flags only, a known codec, a place on 4 KB "
          "inside the resource section")
    check(apart, "no two pages overlap in the file")
    # the page cache split's marks (h3x_resources.py page_flags): a page marked 0x80 holds parts of the types only the
    # processor reads and nothing else, and a converter that marks marks every such page
    processor_types = {bytes.fromhex("09439be63bda48b19947ad2ea1280611"), bytes.fromhex("72d3359d5bcf4e28a26904a5d923e60c")}
    ntype_count, ntype_at, ntype_size = new.r.types
    processor_kinds = {k for k in range(ntype_count)
                       if new.t[ntype_at + k * ntype_size:ntype_at + k * ntype_size + 16] in processor_types}
    # (in a level drawn from copies, --draw-from-copies, so are the models' and the level's own geometry)
    geometry_type = bytes.fromhex("8aeb8021f60a4164970c709123365545")
    copied = h[0x2FB0:0x2FB4] == b"H3XG"
    page_kinds = defaultdict(set)
    for salt, kind, flags, segment, group in new.resources():
        if salt != -1 and 0 <= segment < len(new_segments):
            for page in new_segments[segment][:2]:
                if page >= 0:
                    own = copied and group in ("mode", "sbsp", "sLdT") and \
                        new.t[ntype_at + kind * ntype_size:ntype_at + kind * ntype_size + 16] == geometry_type
                    page_kinds[page].add("copied" if own else kind)
    if copied:
        processor_kinds.add("copied")
    marked = {i for i in range(page_count) if new.page(i)["flags"] & 0x80}
    wrong = [i for i in sorted(marked) if not page_kinds[i] or not page_kinds[i] <= processor_kinds]
    unmarked = [i for i in range(page_count) if i not in marked and page_kinds[i] and page_kinds[i] <= processor_kinds]
    check(not wrong and (not marked or not unmarked),
          f"pages marked for the processor alone: {len(marked)}, every one holding animations or structure data only "
          f"(wrong: {wrong[:8]}); unmarked pages of those types only: {len(unmarked)}")
    check(inflate_ok, f"every page reads and inflates to its size ({total / 1048576:.2f} MB in {stored / 1048576:.2f} MB of file; "
          f"{codecs[0]} deflate, {codecs[-1]} stored as they are)")
    check(hashes_ok, "every page's checksum and three hashes are right (recomputed with the executable's salt)")
    check(counts_ok, "every page's count of parts is the number of segment parts that name it")
    check(shape_ok, f"deflate streams have the retail shape ({walked} walked: blocks {dict(shapes)}, none final, "
          "then one empty final fixed block)")

    # 5. every part of every resource
    old_parts = old.part_lengths()
    new_parts = new.part_lengths()
    old_resources = old.resources()
    type_count, type_at, type_size = old.r.types
    declared = [struct.unpack_from(">hh", old.t, type_at + k * type_size + 0x14) for k in range(type_count)]
    least = {}
    owner = {}
    for index, (salt, kind, flags, segment, group) in enumerate(old_resources):
        if salt != -1 and segment >= 0:
            owner[segment] = (index, kind, group)
    for (segment, tier), (page, offset, length, record) in old_parts.items():
        if page >= 0 and segment in owner:
            natural = 4096 if offset % 4096 == 0 else min(4096, offset & -offset)
            key = (owner[segment][1], tier)
            least[key] = min(least.get(key, 4096), natural)
    compared = bytes_compared = 0
    differ = short = padding = misaligned = shape = 0
    by_group = Counter()
    first_bad = None
    cut_segments = {segment: index for index, segment in cut.items()}
    stripped_segments = set(stripped.values())
    stripped_parts = 0
    left_out = Counter()
    cut_parts = cut_bad = 0
    for (segment, tier), (page, offset, length, record) in sorted(old_parts.items(), key=lambda e: (e[1][0], e[1][1])):
        npage, noffset, nlength, nrecord = new_parts[(segment, tier)]
        if segment in cut_segments:
            # a cut-down texture: a primary part of the size its control data states, zero after it; no secondary part
            o = res_at + cut_segments[segment] * res_size
            stated = struct.unpack_from(">i", nt, info_at + struct.unpack_from(">i", nt, o + 0x14)[0])[0]
            if tier == 1:
                cut_bad += npage >= 0
            else:
                cut_parts += 1
                data = new.page_data(npage)[noffset:noffset + nlength] if npage >= 0 else b""
                if npage < 0 or nlength < stated or any(data[stated:]) or noffset % 4096:
                    cut_bad += 1
                by_group[(owner[segment][2] + " (cut down)", "primary")] += stated
            continue
        if page >= 0 and segment in owner and (
                (new_parts[(segment, 0)][0] < 0 and new_parts[(segment, 1)][0] < 0) or
                (owner[segment][2] == "snd!" and npage >= 0 and nlength == 0 and new.size_total(nrecord) == 0)):
            # a resource given no data at all (--policy ...=none, --drop), a sound part left out (--sound)
            left_out[owner[segment][2]] += 1
            continue
        if segment in stripped_segments and page >= 0 and npage >= 0 and tier == 0:
            stripped_parts += 1
            by_group[(owner[segment][2] + " (stripped)", "primary")] += nlength
            continue
        if (page < 0) != (npage < 0) or record != nrecord:
            shape += 1
            first_bad = first_bad or (segment, tier, "page or size record")
            continue
        if page < 0:
            continue
        a = old.page_data(page)[offset:offset + length]
        b = new.page_data(npage)[noffset:noffset + nlength]
        compared += 1
        bytes_compared += len(a)
        if len(a) != length or len(b) < len(a):
            short += 1
            first_bad = first_bad or (segment, tier, "length")
            continue
        if b[:len(a)] != a:
            differ += 1
            first_bad = first_bad or (segment, tier, "bytes")
        if record >= 0 and nlength != length:
            short += 1
        if any(b[len(a):]):
            padding += 1
            first_bad = first_bad or (segment, tier, "padding")
        if segment in owner:
            kind = owner[segment][1]
            bits = declared[kind][1 if tier else 0]
            want = max(1 << max(0, min(12, bits)), least[(kind, tier)])
            if noffset % want:
                misaligned += 1
                first_bad = first_bad or (segment, tier, "alignment")
            by_group[(owner[segment][2], "secondary" if tier else "primary")] += len(a)
    unowned = sum(1 for (segment, tier), part in old_parts.items() if part[0] >= 0 and segment not in owner)
    check(shape == 0, "every part that had a page has one, every part that had none has none, size records unchanged"
          + (" (but for the parts left out on purpose: " + ", ".join(f"{n} of {g}" for g, n in left_out.items()) + ")" if left_out else ""))
    if cut:
        check(cut_bad == 0, f"the {cut_parts} cut-down textures each have a primary part on 4 KB, as long as their control data "
              "states with nothing but zeros after it, and no secondary part")
    check(differ == 0 and short == 0,
          f"all {compared} {'other ' if cut else ''}parts of the {len(owner)} resources in use read back as the retail bytes "
          f"({bytes_compared} bytes compared"
          + (f"; {unowned} parts of segments no resource uses among them" if unowned else "") + ")")
    check(padding == 0, "after a part's retail bytes there is nothing but zero padding up to the next part")
    if console_layout:
        # all a texture or a model needs is in "bytes necessary": the console's own cache for optional pages is the
        # buffer it copies maps with, and an optional page gets room in the page cache only when there is room to
        # spare (h3x_resources.py refuse_optional_parts). Sounds' second halves are the only second parts such a
        # map may have.
        optional = sorted((owner[segment][2], owner[segment][0]) for (segment, tier), part in new_parts.items()
                          if tier == 1 and part[0] >= 0 and segment in owner and owner[segment][2] != "snd!")
        check(not optional, "no optional part of a texture or of geometry (a map in the console's layout: only sounds have "
              "second parts)" + ("; found: " + ", ".join(f"{group} resource {index}" for group, index in optional[:8])
                                 if optional else ""))
    check(misaligned == 0, "every part starts at an alignment its resource type declares and has in the retail map")
    if first_bad:
        print(f"      first failure: segment {first_bad[0]} tier {first_bad[1]}: {first_bad[2]}")
    # where the game will look: every address a resource's fixups make must fall inside the part its segment names
    outside = pointers = 0
    for index, (salt, kind, flags, segment, group) in enumerate(new.resources()):
        if salt == -1 or segment < 0:
            continue
        for where, fixup_type, target in new.fixups(index):
            if fixup_type not in (2, 3):
                continue
            page, offset, length, record = new_parts[(segment, fixup_type - 2)]
            if page < 0 or record >= 0:
                continue   # no data at all (as in the retail map), or a sound's own offset space (its size records)
            pointers += 1
            outside += not (target < length and offset + target < new.page(page)["size"])
    check(outside == 0, f"all {pointers} places the resources' fixups point to lie inside their parts on the new pages")
    print("      bytes by owner: " + ", ".join(f"{g} {t} {n / 1048576:.2f} MB" for (g, t), n in sorted(by_group.items(), key=lambda e: -e[1])))

    # 6. what the game must hold
    print()
    for index, (before, after) in enumerate(zip(old.necessary(), new.necessary())):
        print(f"zone set {index}: {before[0]} resources required; bytes necessary {before[2]} ({before[2] / 1048576:.2f} MB, "
              f"{before[1]} pages) -> {after[2]} ({after[2] / 1048576:.2f} MB, {after[2]:#010x}, {after[1]} pages)")
    largest_old = max((old.page(p)["size"] for p in {part[0] for part in old_parts.values() if part[0] >= 0}), default=0)
    largest_new = max((new.page(i)["size"] for i in range(page_count)), default=0)
    print(f"largest page: {largest_old / 1048576:.2f} MB -> {largest_new / 1048576:.2f} MB")
    print()
    print("ALL CHECKS PASSED" if not failures else f"{len(failures)} CHECKS FAILED")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
