#!/usr/bin/env python3
"""The tag section of a Halo 3 map as the console's memory sees it. The game loads the whole section (total_tags_size
bytes at tag_memory_base, ending at 0xBFC00000: cache_file_header_verify) and keeps it, so every byte of it is a byte
of the console's memory, as much as any resource.

    h3x_tagpack.py <map> [--measure STRUCT_NAME_SUBSTRING ...]     what the walk reaches; bytes under a struct type
    h3x_tagpack.py --verify <old.map> <new.map>                    the two maps' tags walked in step (below)

The walk is the console's own (port/data/cache_swap.cpp port_cache_swap_tags), from the same tables
(cache_swap_tables.inc, through h3refs.load_tables): the tags header (0x28: group, instance, global tag and interop
fix-up tables), every non-null instance's root struct, and from each struct every tag block (count, address:
count x the element struct), tag data (size, +12 address), tag interop (+0 the descriptor struct) and tag pointer
(the struct it points at). Inline structs and the hs syntax data are inside their parent.

WHAT THE TABLES DO NOT DESCRIBE (Epitaph, retail): the walk reaches 10.72 MB of the 14.19 MB section. Of the rest,
1.53 MB are zero bytes (mostly the cache builder padding groups of tags to 64 KB) and 1.94 MB non-zero bytes no
described field points at, most of it the Xbox 360 shaders' microcode next to the shader templates'
PixelShaderBlock/VertexShaderBlock elements, whose objects carry raw addresses (the swap converts them as numbers). So the tables are NOT a full map of the
section's pointers: a packer that moves everything would break those addresses. What this module does instead is
trim_prefix (h3x_resources.py --tags-trim): it moves only the 'play' tag's tables, which nothing but the play tag's
root points at (pages, segments and size records are named by index everywhere else), and cuts the start of the
section, so no other address changes.

Check (verify): both maps walked in step: every struct's bytes the same but for its pointers, every pointer's target
the same struct with the same bytes, every block the same count, every data blob the same bytes. h3x_swapcheck.py
(the console's port_cache_swap_tags and page conversion, run on this computer) with the untrimmed map as its first
map checks the rest: no bounds error, the same counters, the same bytes of every part after conversion.
"""

import argparse
import os
import struct
import sys
from bisect import bisect_right
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h3refs  # noqa: E402
from h3x_map import MapError, MapFile  # noqa: E402

SKIP, S16, S32, S64, REF, DATA, BLOCK, INTEROP, POINTER, INLINE, HS = range(1, 12)
WIDTH = {SKIP: 1, S16: 2, S32: 4, S64: 8, REF: 16, DATA: 20, BLOCK: 12, INTEROP: 12, POINTER: 4, HS: 4}
TAG_MEMORY_END = 0xBFC00000
ALIGNMENT = 16
SECTION_GRAIN = 0x10000

_TABLES = None


def tables():
    global _TABLES
    if _TABLES is None:
        path = os.path.join(os.environ.get("H3X_PORT_DATA") or os.path.normpath(
            os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data")), "cache_swap_tables.inc")
        _TABLES = h3refs.load_tables(path)
    return _TABLES


class Walk:
    """regions: [(start, end)] tag-section offsets the walk reaches; pointers: [(offset of the address word, weak)];
    instances: [(offset of a struct, struct index)] visited; owner_of: region start -> the struct index that owns it
    (blocks, interops, pointers, roots) or None (data, tables)."""

    def __init__(self, tags, base, header_va):
        self.t, self.base, self.size = tags, base, len(tags)
        self.ops, self.structs, self.names, self.groups = tables()
        self.regions, self.pointers, self.problems = [], [], []
        self.visited = set()
        self.instances = []
        self.region_kind = {}
        self.region_owner = {}            # (start, end) -> the tag (instance index) whose walk reached it first; -1 the header
        self.under = defaultdict(int)     # struct index -> bytes of regions first reached through a block of it
        self.tag = -1
        self._walk(header_va)

    def off(self, va, length):
        o = va - self.base
        if va == 0 or o < 0 or o + length > self.size:
            return None
        return o

    def region(self, start, length, kind):
        if length > 0:
            self.regions.append((start, start + length))
            self.region_kind.setdefault((start, start + length), kind)
            self.region_owner.setdefault((start, start + length), self.tag)

    def _walk(self, header_va):
        t = self.t
        th = self.off(header_va, 0x28)
        if th is None:
            raise MapError("the tags header is outside the tag section")
        self.header_offset = th
        self.region(th, 0x28, "tags header")
        gc, gva, ic, iva, glc, glva, fc, fva = struct.unpack_from(">iIiIiIiI", t, th)
        for k, (count, va, size, name) in enumerate(((gc, gva, 16, "groups"), (ic, iva, 8, "instances"),
                                                       (glc, glva, 8, "global tags"), (fc, fva, 8, "interop fix-ups"))):
            self.pointers.append((th + 4 + 8 * k, count <= 0))
            if count > 0:
                o = self.off(va, count * size)
                if o is None:
                    raise MapError(f"the tags header's {name} table is outside the tag section")
                self.region(o, count * size, name)
                if name == "interop fix-ups":
                    for i in range(count):
                        self.pointers.append((o + 8 * i, False))
        go = self.off(gva, gc * 16)
        groups = [bytes(t[go + 16 * i:go + 16 * i + 4]).decode("latin-1") for i in range(gc)]
        io = self.off(iva, ic * 8)
        self.roots = {}
        stack = []
        for i in range(ic):
            gi, _, va = struct.unpack_from(">hHI", t, io + 8 * i)
            if gi < 0 or va == 0:
                continue
            self.pointers.append((io + 8 * i + 4, False))
            si = self.groups.get(groups[gi])
            if si is None:
                raise MapError(f"tag {i}: group {groups[gi]} has no layout")
            o = self.off(va, self.structs[si][0])
            if o is None:
                raise MapError(f"tag {i}: its root is outside the tag section")
            self.roots[i] = (o, si, groups[gi])
            self.tag = i
            self.region(o, self.structs[si][0], f"root {groups[gi]}")
            stack.append((o, si, si, i))
        self._run(stack)

    def _run(self, stack):
        t, ops, structs = self.t, self.ops, self.structs
        while stack:
            o, si, through, tag = stack.pop()
            self.tag = tag
            key = (o, si)
            if key in self.visited:
                continue
            self.visited.add(key)
            self.instances.append(key)
            size, first, count = structs[si]
            cur = o
            for kind, cnt, arg in ops[first:first + count]:
                if kind == INLINE:
                    esize = structs[arg][0]
                    for k in range(cnt):
                        stack.append((cur + k * esize, arg, through, tag))
                    cur += esize * cnt
                    continue
                if kind == BLOCK:
                    bcount, baddr = struct.unpack_from(">iI", t, cur)
                    esize = structs[arg][0]
                    if bcount > 0 and baddr:
                        bo = self.off(baddr, bcount * esize)
                        if bo is None or esize == 0:
                            self.problems.append(f"block at {cur:#x}: {bcount} x {esize:#x} at {baddr:08x}")
                        else:
                            self.pointers.append((cur + 4, False))
                            if (bo, bo + bcount * esize) not in self.region_kind:
                                self.under[arg] += bcount * esize
                            self.region(bo, bcount * esize, f"block {self.names[arg]}")
                            for k in range(bcount):
                                stack.append((bo + k * esize, arg, arg, tag))
                    elif baddr:
                        self.pointers.append((cur + 4, True))
                elif kind == DATA:
                    dsize, daddr = struct.unpack_from(">i8xI", t, cur)
                    if dsize > 0 and daddr:
                        do = self.off(daddr, dsize)
                        if do is None:
                            self.problems.append(f"data at {cur:#x}: {dsize} at {daddr:08x}")
                        else:
                            self.pointers.append((cur + 12, False))
                            if (do, do + dsize) not in self.region_kind:
                                self.under[through] += dsize
                            self.region(do, dsize, "data")
                    elif daddr:
                        self.pointers.append((cur + 12, True))
                elif kind in (INTEROP, POINTER):
                    va = struct.unpack_from(">I", t, cur)[0]
                    tsize = structs[arg][0]
                    if va and tsize:
                        to = self.off(va, tsize)
                        if to is None:
                            self.problems.append(f"{'interop' if kind == INTEROP else 'pointer'} at {cur:#x}: {va:08x}")
                        else:
                            self.pointers.append((cur, False))
                            self.region(to, tsize, f"{'interop' if kind == INTEROP else 'pointer'} {self.names[arg]}")
                            stack.append((to, arg, arg, tag))
                    if kind == INTEROP:
                        # the runtime and definition addresses: zero in the cache file; noted if not
                        for extra in (4, 8):
                            if struct.unpack_from(">I", t, cur + extra)[0]:
                                self.problems.append(f"interop at {cur:#x}: word +{extra} is not zero")
                cur += WIDTH[kind] * cnt


class Pieces:
    """The walk's regions merged where they overlap: [(start, end)] sorted, and a lookup from an offset."""

    def __init__(self, regions):
        merged = []
        for start, end in sorted(set(regions)):
            if merged and start < merged[-1][1]:
                merged[-1][1] = max(merged[-1][1], end)
            else:
                merged.append([start, end])
        self.pieces = [tuple(p) for p in merged]
        self.starts = [p[0] for p in self.pieces]

    def find(self, offset):
        """Index of the piece holding offset, or None."""
        i = bisect_right(self.starts, offset) - 1
        if i >= 0 and self.pieces[i][0] <= offset < self.pieces[i][1]:
            return i
        return None

    def total(self):
        return sum(end - start for start, end in self.pieces)


# ---- the safe cut: the start of the section ----

def trim_prefix(tags, base, header_va, group_names, grain=SECTION_GRAIN):
    """The section without its first bytes, nothing else moved: the tags must end where they end, so a section
    that loses N bytes at its start keeps every address but those of what it moves. What lies below the first tag
    root is the 'play' tag's tables (codecs, shared files, the page table, sizes, segments) and, after the
    converter, mostly the zeros of the page table it shortened in place. Those tables (blocks of the walk that the
    'play' tag reaches, every one below the lowest root and below any byte the tables do not describe) are moved up
    against that limit, packed, each at its old address modulo ALIGNMENT; the pointers to them (all known to the
    walk) are rewritten; the section then starts grain-aligned at or below the lowest of them.

    Refused (MapError) if a word of data the walk does not reach (where the pointers the tables do not describe live)
    holds an address below the limit, or if any walk pointer points below it at something that does not move. Words
    of described fields with such bits are counted in the report (floats between -0.432 and -0.446 have them).

    Returns (new section bytes, new base, report dict). group_names: instance index -> group (h3x_map tag_groups)."""
    walk = Walk(tags, base, header_va)
    if walk.problems:
        raise MapError(f"the tag walk found {len(walk.problems)} problems, first: {walk.problems[0]}")
    lowest_root = min(o for o, si, g in walk.roots.values())
    # the first byte that may not move: the lowest root, a region another tag owns, or undescribed non-zero data
    pieces = Pieces(walk.regions)
    limit = lowest_root
    play = {i for i, g in group_names.items() if g == "play"}
    for (start, end), owner in walk.region_owner.items():
        if start < limit and (owner not in play or walk.region_kind[(start, end)].startswith("root")):
            limit = start
    covered = bytearray(limit)
    for start, end in pieces.pieces:
        if start < limit:
            covered[start:min(end, limit)] = b"\1" * (min(end, limit) - start)
    for i in range(limit):
        if not covered[i] and tags[i]:
            limit = i
            break
    if any(s < limit < e for s, e in walk.region_kind):
        raise MapError("a region straddles the first byte that may not move")
    moving_pieces = Pieces([(s, e) for s, e in walk.region_kind if e <= limit]).pieces
    # packed downwards against the limit, each keeping its old address modulo ALIGNMENT
    placed = {}
    cursor = limit
    for start, end in reversed(moving_pieces):
        at = cursor - (end - start)
        at -= (at - start) % ALIGNMENT
        placed[(start, end)] = at
        cursor = at
    low = cursor
    cut = (low // grain) * grain
    if cut <= 0:
        raise MapError("nothing to cut: the moved tables reach the section's first grain")
    # Who could point at what moves, other than the walk's own pointers? The 'play' tag's tables are reached through
    # its root alone (pages, segments and size records are named by index everywhere else); the pointers the tables
    # do not describe are those of data the tables do not reach either (the shaders' microcode objects point into
    # themselves). So: refused if a word of the section that no region of the walk holds (undescribed data) has the
    # address of an element of a moved table, or any address below the limit. Words inside regions the walk reaches
    # are fields the tables describe as numbers; those with such bits are counted (the 32-bit floats between -0.432
    # and -0.446 have them: plane equations, markers, physics shapes and GPU functions hold hundreds), not refused.
    known = {location for location, weak in walk.pointers}
    element_starts = set()
    for (start, end), kind in walk.region_kind.items():
        if end <= limit:
            name = kind.split(" ", 1)[1] if kind.startswith("block ") else None
            si = next((i for i, n in enumerate(walk.names) if n == name), None) if name else None
            step = walk.structs[si][0] if si is not None and walk.structs[si][0] else end - start
            element_starts.update(base + a for a in range(start, end, step))
    lo, hi = base, base + limit
    near_misses = in_data = 0
    for at in range(0, len(tags) - 3, 4):
        if at in known:
            continue
        value = struct.unpack_from(">I", tags, at)[0]
        if lo <= value < hi:
            if pieces.find(at) is None:
                raise MapError(f"the word at {at:#x} ({value:08x}), in data the tables do not describe, holds an "
                               "address below the first byte that stays")
            if value in element_starts:
                in_data += 1
            else:
                near_misses += 1
    out = bytearray(tags)
    for start, end in moving_pieces:
        out[start:end] = bytes(end - start)
    for (start, end), at in placed.items():
        out[at:at + end - start] = tags[start:end]

    def moved(offset):
        for (start, end), at in placed.items():
            if start <= offset < end:
                return at + offset - start
        return offset

    rewritten = 0
    for location, weak in walk.pointers:
        value = struct.unpack_from(">I", tags, location)[0]
        target = value - base
        if value and 0 <= target < limit:
            if not any(s <= target < e for s, e in moving_pieces):
                if weak:
                    struct.pack_into(">I", out, moved(location), 0)
                    continue
                raise MapError(f"the pointer at {location:#x} points below the limit, at nothing that moves")
            struct.pack_into(">I", out, moved(location), base + moved(target))
            rewritten += 1
    if any(out[:cut]):
        raise MapError("the part to cut still holds data")
    report = {"cut": cut, "moved": sum(e - s for s, e in moving_pieces), "pieces": len(moving_pieces), "near misses": near_misses, "in data": in_data,
              "pointers": rewritten, "limit": limit, "lowest root": lowest_root}
    return bytes(out[cut:]), base + cut, report


# ---- the check ----

def compare(old_tags, old_base, old_header, new_tags, new_base, new_header):
    """Walks both sections in step (see the head). Returns (structs compared, data blobs compared, problems)."""
    ops, structs, names, groups = tables()
    problems = []

    def ofs(tags, base, va, length):
        o = va - base
        return o if va and 0 <= o and o + length <= len(tags) else None

    oth, nth = ofs(old_tags, old_base, old_header, 0x28), ofs(new_tags, new_base, new_header, 0x28)
    a = struct.unpack_from(">iIiIiIiIII", old_tags, oth)
    b = struct.unpack_from(">iIiIiIiIII", new_tags, nth)
    if [a[i] for i in (0, 2, 4, 6, 8, 9)] != [b[i] for i in (0, 2, 4, 6, 8, 9)]:
        problems.append("the tags headers' counts differ")
    for k, size in ((0, 16), (2, 8), (4, 8)):
        if a[k] > 0:
            x = old_tags[ofs(old_tags, old_base, a[k + 1], a[k] * size):][:a[k] * size]
            y = new_tags[ofs(new_tags, new_base, b[k + 1], b[k] * size):][:b[k] * size]
            if k == 2:
                # instances: group and salt the same, a root where the other has one
                for i in range(a[k]):
                    if x[8 * i:8 * i + 4] != y[8 * i:8 * i + 4] or (x[8 * i + 4:8 * i + 8] == bytes(4)) != (y[8 * i + 4:8 * i + 8] == bytes(4)):
                        problems.append(f"instance {i} differs")
            elif x != y:
                problems.append(f"table {k} differs")
    ogroups = [bytes(old_tags[ofs(old_tags, old_base, a[1], 16) + 16 * i:][:4]).decode("latin-1") for i in range(a[0])]
    stack = []
    oio, nio = ofs(old_tags, old_base, a[3], a[2] * 8), ofs(new_tags, new_base, b[3], b[2] * 8)
    for i in range(a[2]):
        gi, _, ova = struct.unpack_from(">hHI", old_tags, oio + 8 * i)
        nva = struct.unpack_from(">I", new_tags, nio + 8 * i + 4)[0]
        if gi < 0 or ova == 0:
            continue
        si = groups[ogroups[gi]]
        stack.append((ofs(old_tags, old_base, ova, 1), ofs(new_tags, new_base, nva, 1), si))
    seen = set()
    count_structs = count_data = 0
    while stack:
        o, n, si = stack.pop()
        if o is None or n is None:
            problems.append(f"a struct {names[si]} is missing")
            continue
        if (o, si) in seen:
            continue
        seen.add((o, si))
        count_structs += 1
        size, first, count = structs[si]
        co, cn = o, n
        for kind, cnt, arg in ops[first:first + count]:
            if kind == INLINE:
                esize = structs[arg][0]
                for k in range(cnt):
                    stack.append((co + k * esize, cn + k * esize, arg))
                co += esize * cnt
                cn += esize * cnt
                continue
            width = WIDTH[kind] * cnt
            if kind in (SKIP, S16, S32, S64, REF, HS):
                if old_tags[co:co + width] != new_tags[cn:cn + width]:
                    problems.append(f"{names[si]} +{co - o:#x}: bytes differ")
            elif kind == BLOCK:
                oc, oa = struct.unpack_from(">iI", old_tags, co)
                nc, na = struct.unpack_from(">iI", new_tags, cn)
                if oc != nc or old_tags[co + 8:co + 12] != new_tags[cn + 8:cn + 12]:
                    problems.append(f"{names[si]} +{co - o:#x}: block count or definition differs")
                esize = structs[arg][0]
                if oc > 0 and oa and esize:
                    x, y = ofs(old_tags, old_base, oa, oc * esize), ofs(new_tags, new_base, na, nc * esize)
                    for k in range(oc):
                        stack.append((None if x is None else x + k * esize, None if y is None else y + k * esize, arg))
            elif kind == DATA:
                od = struct.unpack_from(">iIII", old_tags, co)
                nd = struct.unpack_from(">iIII", new_tags, cn)
                if od[:3] != nd[:3] or old_tags[co + 16:co + 20] != new_tags[cn + 16:cn + 20]:
                    problems.append(f"{names[si]} +{co - o:#x}: data header differs")
                if od[0] > 0 and od[3]:
                    x, y = ofs(old_tags, old_base, od[3], od[0]), ofs(new_tags, new_base, nd[3], nd[0])
                    count_data += 1
                    if x is None or y is None or old_tags[x:x + od[0]] != new_tags[y:y + od[0]]:
                        problems.append(f"{names[si]} +{co - o:#x}: data differs")
            elif kind in (INTEROP, POINTER):
                ova = struct.unpack_from(">I", old_tags, co)[0]
                nva = struct.unpack_from(">I", new_tags, cn)[0]
                if kind == INTEROP and old_tags[co + 4:co + 12] != new_tags[cn + 4:cn + 12]:
                    problems.append(f"{names[si]} +{co - o:#x}: interop words differ")
                tsize = structs[arg][0]
                if ova and tsize:
                    stack.append((ofs(old_tags, old_base, ova, tsize), ofs(new_tags, new_base, nva, tsize), arg))
                elif bool(ova) != bool(nva):
                    problems.append(f"{names[si]} +{co - o:#x}: pointer differs")
            co += width
            cn += width
    return count_structs, count_data, problems


def measure(m, names_wanted):
    walk = Walk(m.tags, m.base, m.tags_header_va)
    pieces = Pieces(walk.regions)
    print(f"{os.path.basename(m.path)}: tag section {len(m.tags)} bytes ({len(m.tags) / 1048576:.2f} MB); the walk reaches "
          f"{pieces.total()} bytes in {len(pieces.pieces)} pieces ({len(walk.regions)} regions, {len(walk.instances)} structs, "
          f"{len(walk.pointers)} pointers); {len(walk.problems)} problems" + (f", first: {walk.problems[0]}" if walk.problems else ""))
    gaps = len(m.tags) - pieces.total()
    print(f"  not reached: {gaps} bytes ({gaps / 1048576:.2f} MB)")
    ops, structs, names, groups = tables()
    for want in names_wanted:
        hits = [(si, size) for si, size in walk.under.items() if want.lower() in names[si].lower()]
        for si, size in sorted(hits, key=lambda e: -e[1]):
            print(f"  under {names[si]}: {size / 1048576:.2f} MB (its blocks' elements, and the data and blocks below them "
                  "first reached through it)")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("maps", nargs="+")
    parser.add_argument("--measure", action="append", default=[])
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.verify:
        old, new = MapFile(args.maps[0]), MapFile(args.maps[1])
        n_structs, n_data, problems = compare(old.tags, old.base, old.tags_header_va, new.tags, new.base, new.tags_header_va)
        print(f"compared {n_structs} structs and {n_data} data blobs: {len(problems)} differences")
        for p in problems[:20]:
            print("  " + p)
        return 1 if problems else 0
    for path in args.maps:
        measure(MapFile(path), args.measure)
    return 0


if __name__ == "__main__":
    sys.exit(main())
