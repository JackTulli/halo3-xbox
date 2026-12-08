#!/usr/bin/env python3
"""Converts a retail Halo 3 map for the original Xbox (port/xbox/PLAN.md, M3).

    h3x_convert.py <halo3.iso> <map> <cache_swap_tables.inc> <out.map> [--end 0x83C00000]

STATUS: the fallback. The console now keeps the 360's addresses: its pool is mapped at the top
of the 360's window (port/xbox/src/nx_kernel.c reserve_pool), so retail maps load with their
tags where they were prelinked and nothing needs rebasing. This rebaser is kept for a console
whose kernel uses that address range. Its known gap: the tag layouts type some pointers as
plain integers, which it does not move: the shader microcode pointers (PixelShaderBlock +0x4c,
VertexShaderBlock +0x4c), Havok's HkArrayBase data pointers (in the MOPP code headers), and
any inside the shader blobs the layouts do not describe (port/xbox/analysis notes). The
converter's own job is the cuts and the console's formats (textures, sound, tags).

Version 1 rebases the tag section. Every map's tags end at the 360 pool's end (0xBFC00000);
on the console the pool ends at XBOX_TAG_MEMORY_END (port/xbox/include/xbox_memory.h), and
cache_file_header_verify wants tag_memory_base + total_tags_size to equal it. So every
pointer into the tag section moves by one delta:
  - the header's tags_header, tag_memory_base and allocation ranges;
  - the tags header's tables, every instance's definition;
  - every field the tag layouts (port/data/cache_swap_tables.inc) give as a pointer: block
    and data addresses, tag reference names, interop and pointer targets.
Byte order stays big-endian: the game converts the tag section and each resource page to
host order when it loads them (include/cache/cache_file_byte_swap.h). The digest and
signature no longer match; the console's build skips them
(port/xbox/override/tu/blamlibxbox/cache_files.cpp, security_functions.cpp).

Navigation reads the original bytes and patches a copy, so a block shared by several tags
is never followed through an address already moved. Afterwards the tag section is scanned
for words that still look like old tag addresses (fields the layouts do not give as
pointers), and the converted tags are walked again from their new base: the references
found must match the original's.
"""

import argparse
import os
import struct
import sys
from bisect import bisect_right

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import iso_get  # noqa: E402
from h3tags import Map  # noqa: E402
from h3refs import load_tables, Walker, BLOCK, DATA, REF, INTEROP, POINTER, INLINE, WIDTH  # noqa: E402

XBOX_TAG_MEMORY_END = 0x83C00000  # port/xbox/include/xbox_memory.h
HEADER_TAGS_HEADER = 0x10
HEADER_TOTAL_TAGS_SIZE = 0x18
HEADER_TAG_MEMORY_BASE = 0x2E8
HEADER_RANGES = 0x2F0  # six { start, size }


def be32(buffer, offset):
    return struct.unpack_from(">I", buffer, offset)[0]


class Rebaser:
    def __init__(self, m, ops, structs, groups, new_end):
        self.m, self.ops, self.structs, self.groups = m, ops, structs, groups
        self.orig = bytes(m.t)
        self.out = bytearray(m.t)
        self.old_base = m.base
        self.total = m.total
        self.old_end = self.old_base + self.total
        self.new_base = (new_end - self.total) & 0xffffffff
        self.delta = (self.new_base - self.old_base) & 0xffffffff
        self.patched = set()
        self.seen = set()
        self.pointerful = {}
        # the bytes the layouts describe (struct bodies, block arrays, tag data), as (start, end)
        self.covered = []

    def cover(self, start, size, label=None):
        if size > 0:
            self.covered.append((start, start + size))
            if self.labels is not None:
                self.labels.append((start, start + size, label))

    labels = None

    def in_range(self, value):
        return self.old_base <= value < self.old_end

    def patch(self, offset):
        if offset in self.patched or offset + 4 > len(self.orig):
            return
        value = be32(self.orig, offset)
        if self.in_range(value):
            struct.pack_into(">I", self.out, offset, (value + self.delta) & 0xffffffff)
            self.patched.add(offset)

    def has_pointers(self, si, stack=()):
        """Does struct si (or what it points to or contains) hold a pointer field?"""
        if si in self.pointerful:
            return self.pointerful[si]
        if si in stack:
            return False
        size, first, count = self.structs[si]
        result = False
        for kind, cnt, arg in self.ops[first:first + count]:
            if kind in (BLOCK, DATA, REF, INTEROP, POINTER) or (kind == INLINE and self.has_pointers(arg, stack + (si,))):
                result = True
                break
        self.pointerful[si] = result
        return result

    def walk(self, si, off):
        size, first, count = self.structs[si]
        cur = off
        for kind, cnt, arg in self.ops[first:first + count]:
            if kind == REF:
                for k in range(cnt):
                    self.patch(cur + 16 * k + 4)  # the name
                cur += 16 * cnt
            elif kind == BLOCK:
                bcount, baddr = struct.unpack_from(">iI", self.orig, cur)
                self.patch(cur + 4)
                self.patch(cur + 8)
                esize = self.structs[arg][0]
                if bcount > 0 and esize and self.in_range(baddr):
                    bo = baddr - self.old_base
                    if (bo, arg) not in self.seen and bo + bcount * esize <= len(self.orig):
                        self.seen.add((bo, arg))
                        self.cover(bo, bcount * esize, ("block", arg))
                        if self.has_pointers(arg):
                            for k in range(bcount):
                                self.walk(arg, bo + k * esize)
                cur += 12
            elif kind == DATA:
                dsize, daddr = struct.unpack_from(">i8xI", self.orig, cur)
                if dsize > 0 and self.in_range(daddr):
                    self.cover(daddr - self.old_base, dsize, ("data", si, cur - off))
                self.patch(cur + 12)
                self.patch(cur + 16)
                cur += 20
            elif kind == INTEROP:
                target = be32(self.orig, cur)
                for k in range(3):
                    self.patch(cur + 4 * k)
                self.follow(target, arg)
                cur += 12
            elif kind == POINTER:
                target = be32(self.orig, cur)
                self.patch(cur)
                self.follow(target, arg)
                cur += 4
            elif kind == INLINE:
                esize = self.structs[arg][0]
                if self.has_pointers(arg):
                    for k in range(cnt):
                        self.walk(arg, cur + k * esize)
                cur += esize * cnt
            else:
                cur += WIDTH[kind] * cnt

    def follow(self, target, si):
        tsize = self.structs[si][0]
        if tsize and self.in_range(target):
            to = target - self.old_base
            if (to, si) not in self.seen and to + tsize <= len(self.orig):
                self.seen.add((to, si))
                self.cover(to, tsize, ("struct", si))
                if self.has_pointers(si):
                    self.walk(si, to)

    def run(self):
        m, orig = self.m, self.orig
        th = self.m.tags_header - self.old_base
        group_count, groups_va, inst_count, inst_va, global_count, global_va, interop_count, interop_va = \
            struct.unpack_from(">iIiIiIiI", orig, th)
        for field in (4, 0xC, 0x14, 0x1C):
            self.patch(th + field)
        go = groups_va - self.old_base
        group_tags = [orig[go + 16 * i: go + 16 * i + 4].decode("latin-1") for i in range(group_count)]
        io = interop_va - self.old_base
        for i in range(max(0, interop_count)):
            self.patch(io + 8 * i)
        ins = inst_va - self.old_base
        self.instances = []
        for i in range(inst_count):
            gi, salt, va = struct.unpack_from(">hHI", orig, ins + 8 * i)
            if gi < 0 or not self.in_range(va):
                continue
            self.patch(ins + 8 * i + 4)
            si = self.groups.get(group_tags[gi])
            self.instances.append((va, group_tags[gi], i))
            if si is not None:
                self.follow(va, si)
        # the tags header and its tables are described too
        self.cover(th, 0x28)
        self.cover(go, 16 * group_count)
        self.cover(ins, 8 * inst_count)
        self.cover(io, 8 * max(0, interop_count))
        return self

    def header(self, header):
        out = bytearray(header)
        tags_header = be32(header, HEADER_TAGS_HEADER)
        struct.pack_into(">I", out, HEADER_TAGS_HEADER, (tags_header + self.delta) & 0xffffffff)
        struct.pack_into(">I", out, HEADER_TAG_MEMORY_BASE, self.new_base)
        for i in range(6):
            start = be32(header, HEADER_RANGES + 8 * i)
            if self.in_range(start):
                struct.pack_into(">I", out, HEADER_RANGES + 8 * i, (start + self.delta) & 0xffffffff)
        return bytes(out)

    def leftovers(self, names):
        """Aligned words of the original tag section that hold an old tag address but sit in no
        pointer field. Inside bytes the layouts describe they are values that happen to look like
        addresses (0xBF800000 is the float -1.0); outside them they may be pointers the layouts
        miss: those are listed by the tag they sit in."""
        merged = []
        for start, end in sorted(self.covered):
            if merged and start <= merged[-1][1]:
                if end > merged[-1][1]:
                    merged[-1][1] = end
            else:
                merged.append([start, end])
        starts_cov = [c[0] for c in merged]
        starts = sorted(self.instances)
        addresses = [s[0] for s in starts]
        counts = {}
        in_data = 0
        outside = 0
        orig = self.orig
        for off in range(0, len(orig) - 3, 4):
            value = be32(orig, off)
            if not (self.old_base <= value < self.old_end) or off in self.patched:
                continue
            c = bisect_right(starts_cov, off) - 1
            if c >= 0 and off < merged[c][1]:
                in_data += 1
                continue
            outside += 1
            where = bisect_right(addresses, self.old_base + off) - 1
            key = starts[where][1] + " " + names.get(starts[where][2], "?") if where >= 0 else "(before the first tag)"
            counts[key] = counts.get(key, 0) + 1
        covered_bytes = sum(e - s for s, e in merged)
        return in_data, outside, covered_bytes, sorted(counts.items(), key=lambda kv: -kv[1])


def reference_count(m, buffer, base, ops, structs, names, groups):
    """References a walk of a tag section finds (h3refs.Walker), from a given base."""
    saved = (m.t, m.base)
    m.t, m.base = buffer, base
    try:
        tags = m.tags()
        o = m.at(m.tags_header_override if hasattr(m, "tags_header_override") else m.tags_header, 0x28)
        inst_count, inst_va = struct.unpack_from(">iI", m.t, o + 8)
        io = m.at(inst_va, inst_count * 8)
        inst = [(i, struct.unpack_from(">H", m.t, io + i * 8 + 2)[0]) for i in range(inst_count)]
        w = Walker(m, ops, structs, names, groups, inst)
        total = 0
        for idx, group, name, va, size in tags:
            si = groups.get(group)
            off = m.at(va, structs[si][0]) if si is not None else None
            if off is None:
                continue
            found = set()
            w.walk(si, off, lambda top, ti, elem, sub, found=found: found.add(ti))
            found.discard(idx)
            total += len(found)
        return total, len(tags)
    finally:
        m.t, m.base = saved


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("iso")
    parser.add_argument("map")
    parser.add_argument("tables")
    parser.add_argument("out")
    parser.add_argument("--end", type=lambda text: int(text, 0), default=XBOX_TAG_MEMORY_END)
    parser.add_argument("--no-check", action="store_true")
    args = parser.parse_args()

    ops, structs, names, groups = load_tables(args.tables)
    with open(args.iso, "rb") as f:
        _, files = iso_get.entries(f)
        hit = [e for e in files if e[0].lower() == f"maps/{args.map.lower()}.map"]
        if not hit:
            sys.exit(f"no maps/{args.map}.map on the disc")
        path, pos, length = hit[0]
        m = Map(f, pos, length)
        if not m.total:
            sys.exit(f"{args.map}: no tag section (a shared resource map: copy it as it is)")
        if m.base + m.total != 0xBFC00000:
            print(f"note: the tags end at {m.base + m.total:#x}, not the 360 pool's end")
        tag_names = {i: n for i, n in enumerate(m.names)}
        r = Rebaser(m, ops, structs, groups, args.end).run()
        header = r.header(m.h)
        tag_file_offset = m.tags_offset + m.sec_addr[2]
        print(f"{args.map}: tags {m.total / 2**20:.2f} MB at {r.old_base:#010x} -> {r.new_base:#010x} "
              f"(delta {r.delta:#010x}); {len(r.patched)} pointers moved, {len(r.instances)} tags")
        in_data, outside, covered_bytes, by_tag = r.leftovers(tag_names)
        print(f"  the layouts describe {covered_bytes / 2**20:.2f} of {m.total / 2**20:.2f} MB; words that look like old "
              f"tag addresses: {in_data} inside described values (floats such as -1.0), {outside} in undescribed bytes")
        for key, count in by_tag[:12]:
            print(f"    {count:6d}  {key}")
        if not args.no_check:
            before = reference_count(m, r.orig, r.old_base, ops, structs, names, groups)
            m_tags_header = m.tags_header
            m.tags_header = (m_tags_header + r.delta) & 0xffffffff
            after = reference_count(m, bytes(r.out), r.new_base, ops, structs, names, groups)
            m.tags_header = m_tags_header
            print(f"  references walked: {before[0]} before, {after[0]} after ({before[1]} / {after[1]} tags)"
                  + ("" if before == after else "  MISMATCH"))
        # the map file: the header and the tag section replaced, the rest copied
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "wb") as o:
            f.seek(pos)
            done = 0
            while done < length:
                chunk = f.read(min(length - done, 8 << 20))
                o.write(chunk)
                done += len(chunk)
            o.seek(0)
            o.write(header)
            o.seek(tag_file_offset)
            o.write(r.out)
    print(f"  written {args.out} ({length / 2**20:.1f} MB)")


if __name__ == "__main__":
    main()
