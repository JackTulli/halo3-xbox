#!/usr/bin/env python3
"""Thins out a converted map's small plants (Halo 3's "decorators": grass, ferns, vines, pebbles, litter), or takes
them out altogether.

    h3x_plants.py <converted.map> <out.map> (--keep SHARE [--near SCALE] | --none) [--tall UNITS]
                  [--salt-file FILE | --disc DIR] [--report FILE]
    h3x_plants.py <converted.map> --list

A level's plants are no objects: each cluster of its 'sbsp' has a list of groups (0x30 bytes: how many copies, which
of the level's decorator sets, which instance buffer and where in it), each copy is a 16-byte record in a vertex
buffer of the level's own (declaration 20), and the set ('dctr') names one small model, one texture and the
distances its copies fade between. The console draws every copy in range as a mesh of its own, two-sided and alpha
tested: on Guardian they were four of every five things drawn.

--keep 0.25   one copy in four stays, spread evenly over each group; the others leave the buffer, so that it takes
              that much less memory
--near 0.6    the copies that stay fade at 0.6 of their distances
(either way)  the lists of copies that no group names go: the campaign's levels were shipped with old ones in them
              (The Storm: 86,138 copies, 1.3 MB), which the game loads and never draws
--none        no copy stays, and the models and textures nothing else uses get no data (as h3x_resources.py --drop)

TREES STAY AS THEY ARE, all of their copies at their own distances, whatever is asked (a set whose name says it is
one: they are cover, and part of the level's shape). --keep also leaves whole what is drawn from 40 units on or
further (Bungie's own mark for what must not vanish), the bushes a player can hide behind, and whatever stands taller
than --tall units (1.4: some 4 m). A multiplayer map's trees are no decorators at all: they are the level's own.

Only the pages that hold plants are written anew; every other page keeps its bytes and its deflate stream, and the
tags do not move (h3x_animpack.py, after which this runs, does the same).
"""

import argparse
import fnmatch
import math
import os
import struct
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.environ.get("H3X_TOOLS") or HERE     # (beside h3x_resources.py in port/xbox/tools)
sys.path.insert(0, TOOLS)
import h3x_geometry as G  # noqa: E402
import h3x_hash  # noqa: E402
import h3x_resources as R  # noqa: E402
import h3x_textures  # noqa: E402
from h3x_map import MapError, MapFile  # noqa: E402

DECLARATION = 20                    # g_rasterizer_vertex_buffer_declarations: decorator instances
RECORD = 16
# structure_bsp (include/structures/structure_bsp_tag.h): clusters, decorator_sets, decorator_instance_buffer
BSP, BSP_CLUSTERS, BSP_SETS, BSP_INSTANCES = 0x388, 0xB4, 0x1BC, 0x1C8
CLUSTER, CLUSTER_GROUPS = 0xDC, 0xAC
GROUP = 0x30                        # s_decorator_group: u16 copies, u8 set, u8 buffer, u32 offset, origin, radius, step, centre
SET, SET_TEXTURE, SET_FADE = 0x70, 0x20, 0x64
MODEL_GEOMETRY = 0x64               # render_model_definition.render_geometry
TREE_NAMES = ("*tree*", "*trunk*")
BUSH_NAMES = ("*deadlock_scrub_bushes*",)       # (High Ground's: a Spartan's width and more, 0.9 units tall)
FAR = 40.0                          # units: a set drawn as far as this is scenery, not clutter


class Set:
    """One decorator set of the map: its groups in every structure, and what becomes of it."""

    def __init__(self, m, tag):
        self.tag, self.name = tag, m.tag_names.get(tag, f"tag {tag}")
        self.at = m.at(m.tag_addresses[tag], SET)
        self.model = m.u32(self.at + 12)
        self.texture = m.u32(self.at + SET_TEXTURE + 12)
        self.fade_start, self.fade_end = struct.unpack_from(">ff", m.tags, self.at + SET_FADE)
        self.groups = []
        self.copies = self.kept = 0
        self.heights = []
        self.share, self.why = None, ""
        self.extent = (0.0, 0.0, 0.0)
        model = self.model & 0xFFFF
        if self.model != 0xFFFFFFFF and m.tag_groups.get(model) == "mode":
            geometry = m.at(m.tag_addresses[model], MODEL_GEOMETRY + 0x84) + MODEL_GEOMETRY
            bounds = m.block(geometry + 0x10, 0x2C)
            if bounds.count:
                x0, x1, y0, y1, z0, z1 = struct.unpack_from(">6f", m.tags, bounds.offset(0) + 4)
                self.extent = (x1 - x0, y1 - y0, z1 - z0)

    @property
    def height(self):
        """The height nine copies in ten stay under, in world units (1 = 3.05 m)."""
        ordered = sorted(self.heights)
        return ordered[(len(ordered) - 1) * 9 // 10] if ordered else 0.0


class PlantGroup:
    __slots__ = ("at", "count", "set", "buffer", "offset", "step", "kept", "new_offset", "geometry")


def copy_height(record, extent):
    """How tall a copy stands: its model's box, turned and scaled as the console draws it (xr_game_draw_decorators:
    q p q* of the four signed bytes over 127, twice over)."""
    x, y, z, w = (max(-127, b) / 127.0 for b in struct.unpack_from(">4b", record, 8))
    return (abs(4 * (x * z - w * y)) * extent[0] + abs(4 * (y * z + w * x)) * extent[1]
            + abs(2 * (w * w - x * x - y * y + z * z)) * extent[2])


def spread(n):
    """Every number of 16 bits' bits taken apart, two zeros between."""
    n = (n | n << 16) & 0x030000FF0000FF
    n = (n | n << 8) & 0x0300F00F00F00F
    n = (n | n << 4) & 0x30C30C30C30C3
    return (n | n << 2) & 0x9249249249249


def evenly(records, keep):
    """Which `keep` of the records (their numbers, in rising order): evenly spaced along a curve through the group's
    space, so that what stays covers the same ground."""
    count = len(records)
    if keep >= count:
        return list(range(count))
    if keep <= 0:
        return []
    order = sorted(range(count), key=lambda i: (sum(spread(v) << k for k, v in enumerate(
        struct.unpack_from(">3H", records[i]))), i))
    return sorted(order[(2 * k + 1) * count // (2 * keep)] for k in range(keep))


def read_plants(m, geometries):
    """({tag: Set}, [PlantGroup], [the geometry that holds a structure's instance buffers]) of the map's structures."""
    by_structure = {s: g for g in geometries for s in g.structures}
    sets, groups, holders = {}, [], []
    for tag, group in m.tag_groups.items():
        if group != "sbsp":
            continue
        s = m.at(m.tag_addresses[tag], BSP)
        names = m.block(s + BSP_SETS, 16)
        clusters = m.block(s + BSP_CLUSTERS, CLUSTER)
        geometry = by_structure.get(s + BSP_INSTANCES)
        if geometry is not None:
            holders.append(geometry)
        for c in range(clusters.count):
            block = m.block(clusters.offset(c) + CLUSTER_GROUPS, GROUP)
            for i in range(block.count):
                p = PlantGroup()
                p.at = block.offset(i)
                p.count, which, p.buffer, p.offset = struct.unpack_from(">HBBI", m.tags, p.at)
                p.step = struct.unpack_from(">3f", m.tags, p.at + 0x18)
                if which >= names.count:
                    raise MapError(f"{m.tag_names.get(tag)}: a decorator group of set {which} of {names.count}")
                handle = m.u32(names.offset(which) + 12)
                p.set = None
                if handle != 0xFFFFFFFF:
                    if m.tag_groups.get(handle & 0xFFFF) != "dctr":
                        raise MapError(f"{m.tag_names.get(tag)}: decorator set {which} is no 'dctr' tag")
                    p.set = sets.get(handle & 0xFFFF) or sets.setdefault(handle & 0xFFFF, Set(m, handle & 0xFFFF))
                    p.set.groups.append(p)
                    p.set.copies += p.count
                p.geometry, p.kept, p.new_offset = geometry, None, p.offset
                groups.append(p)
    return sets, groups, holders


def decide(sets, options):
    for s in sets.values():
        name = s.name.lower().split("decorators" + chr(92))[-1]
        if any(fnmatch.fnmatchcase(name, pattern) for pattern in TREE_NAMES):
            s.share, s.why = 1.0, "a tree"
        elif options.none:
            s.share = 0.0
        elif any(fnmatch.fnmatchcase(name, pattern) for pattern in BUSH_NAMES):
            s.share, s.why = 1.0, "a bush to hide behind"
        elif s.fade_end >= FAR:
            s.share, s.why = 1.0, f"drawn from {s.fade_end:.0f} units"
        elif s.height > options.tall:
            s.share, s.why = 1.0, "tall"
        else:
            s.share = options.keep


def lay_out(m, geometries, sizes, blocked):
    """New places for the buffers of the geometry resources whose instance buffers change. sizes: {(resource, buffer's
    place in the list): new size}. As h3x_geometry.plan(): resources that share a fix-up list get the same places.
    Returns [(geometry, [new offset of each buffer], length)]."""
    lists = defaultdict(list)
    for g in geometries:
        lists[g.fixups_at if g.fixups_at is not None else ("alone", g.resource)].append(g)
    out = []
    for members in lists.values():
        if not any((g.resource, k) in sizes for g in members for k in range(len(g.buffers))):
            continue
        first = members[0]
        for g in members:
            if g.problem or g.resource in blocked:
                raise MapError(f"{g.name}: {g.problem or blocked[g.resource]}")
            if [(b.location, b.offset) for b in g.buffers] != [(b.location, b.offset) for b in first.buffers]:
                raise MapError(f"{g.name}: it shares its fix-up list with a resource of another shape")
        size = lambda g, k: sizes.get((g.resource, k), g.buffers[k].size)     # noqa: E731
        offsets = [b.offset for b in first.buffers]
        cursor = 0
        for k in sorted(range(len(offsets)), key=lambda k: (offsets[k] is None, offsets[k] or 0, k)):
            if first.buffers[k].offset is None:
                continue
            longest = max(size(g, k) for g in members)
            offsets[k] = R.round_up(cursor, 4) if longest else 0
            if longest:
                cursor = offsets[k] + longest
        for g in members:
            length = max([offsets[k] + size(g, k) for k in range(len(offsets)) if size(g, k)], default=0)
            out.append((g, offsets, length))
    return out


def only_plants(m, sets):
    """The tags nothing but the sets given leads to: their models, the models' materials, the textures."""
    edges = h3x_textures.tag_references(m)
    for tag, group in m.tag_groups.items():
        if group in ("zone", "play"):       # (they name the owner of every resource: that is no use of a tag)
            edges.pop(tag, None)

    def reach(roots, barred=()):
        seen, stack = set(), list(roots)
        while stack:
            tag = stack.pop()
            if tag in seen or tag in barred:
                continue
            seen.add(tag)
            stack.extend(edges.get(tag, ()))
        return seen
    referenced = {target for targets in edges.values() for target in targets}
    roots = [tag for tag, group in m.tag_groups.items()
             if (tag not in referenced or group == "scnr") and group not in ("zone", "play")]
    return reach(sets) - reach(roots, barred=set(sets))


def own_alignment(offset):
    """What a part's own place shows, up to 16 bytes: a map made with an older recipe has loosely packed parts, and its
    types' common alignment (assign_classes) falls to theirs."""
    return min(16, offset & -offset) if offset else 16


def rebuild_pages(parts, pages, changed, salt, level):
    """The pages that hold a part in `changed` ({(segment, tier): new bytes}) laid out anew, every other as it is."""
    by_page = defaultdict(list)
    for part in parts:
        by_page[part.new_page].append(part)
    count = 0
    for index, page in enumerate(pages):
        page_parts = by_page.get(index, [])
        gone = page.count != len(page_parts)
        if not gone and not any((p.segment, p.tier) in changed for p in page_parts):
            continue
        old, data = page.data, bytearray()
        together = defaultdict(list)
        for p in page_parts:
            together[(p.new_offset, p.length)].append(p)
        page.placed = []
        for (offset, length), group in sorted(together.items()):
            bodies = {bytes(changed.get((p.segment, p.tier), old[offset:offset + length])) for p in group}
            if len(bodies) != 1:
                raise MapError(f"page {index}: two parts at one place that would differ")
            body = bodies.pop()
            alignment = max(max(p.alignment, own_alignment(p.offset)) for p in group)
            data += bytes(R.round_up(len(data), alignment) - len(data))
            for p in group:
                p.new_offset, p.length = len(data), len(body)
                page.placed.append((p, p.new_offset))
            data += body
        page.count = len(page_parts)
        page.data = bytes(data)
        page.size = len(data)
        page.raw = h3x_hash.deflate(page.data, level) if page.compressed and page.size else page.data
        if page.compressed and page.size and h3x_hash.inflate(page.raw, page.size) != page.data:
            raise MapError("a new page does not inflate to what was put in")
        page.hashes = h3x_hash.page_hashes(salt, page.data)
        count += 1
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("output", nargs="?")
    parser.add_argument("--keep", type=float, default=1.0, metavar="SHARE", help="the share of the copies that stays")
    parser.add_argument("--near", type=float, default=1.0, metavar="SCALE", help="the copies' distances, by this")
    parser.add_argument("--none", action="store_true", help="no copies, and no data for what only they use")
    parser.add_argument("--tall", type=float, default=1.4, metavar="UNITS", help="a set taller than this stays whole")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--disc", help="where default.xex and default.pe are (else $HALO3_DISC)")
    parser.add_argument("--salt-file", help="the 34 bytes the page checksums start from, in a file, instead of --disc")
    parser.add_argument("--level", type=int, default=9)
    parser.add_argument("--report")
    options = parser.parse_args()
    if not options.output and not options.list:
        parser.error("an output, or --list")
    if options.none:
        options.keep = 0.0
    if not 0.0 <= options.keep <= 1.0 or not 0.0 < options.near <= 1.0:
        parser.error("--keep is 0 to 1, --near above 0 to 1")
    options.keep_pages = True
    lines = []

    def log(text):
        lines.append(text)
        print(text, flush=True)

    m = MapFile(options.input)
    salt = h3x_hash.find_salt(os.path.join(options.disc, "default.xex") if options.disc else None,
                              os.path.join(options.disc, "default.pe") if options.disc else None, options.salt_file,
                              near=(os.path.dirname(os.path.abspath(options.input)),))
    parts, _ = R.collect_parts(m)
    R.assign_classes(m, parts, options)
    pages = R.keep_pages(m, parts, R.Sources(m, os.path.dirname(os.path.abspath(options.input)), salt), lambda text: None)
    primary = {part.resource: part for part in parts if part.tier == 0 and part.resource >= 0}
    before_pages = {resource: part.page for resource, part in primary.items()}
    before = R.necessary_bytes(m, before_pages, {p: m.page(p)["size"] for p in set(before_pages.values())})
    geometries = G.collect(m)
    sets, groups, holders = read_plants(m, geometries)

    def part_data(part):
        return pages[part.new_page].data[part.new_offset:part.new_offset + part.length]

    # the copies' records, and how tall they stand
    records = {}
    for p in groups:
        if p.set is None or p.count == 0:
            continue
        g = p.geometry
        part = primary.get(g.resource) if g else None
        b = g.vertex_buffers[p.buffer] if g and p.buffer < len(g.vertex_buffers) else None
        if b is None or b.declaration != DECLARATION or b.stride != RECORD:
            raise MapError(f"{p.set.name}: a group whose copies are in no instance buffer")
        if b.count == 0 or part is None or part.length == 0:
            p.count = 0                     # (a map whose copies went before: h3x_geometry.py --drop-decorator-copies)
            p.set.copies = sum(q.count for q in p.set.groups)
            continue
        if p.offset % RECORD or p.offset + p.count * RECORD > b.size:
            raise MapError(f"{p.set.name}: a group that runs past its instance buffer")
        at = part.new_offset + b.offset + p.offset
        data = pages[part.new_page].data
        records[p.at] = [bytes(data[at + k * RECORD:at + (k + 1) * RECORD]) for k in range(p.count)]
        p.set.heights += [copy_height(r, p.set.extent) for r in records[p.at]]
    decide(sets, options)

    # which copies stay: each set's share over all of its groups, so that groups of one or two copies thin out too
    for s in sets.values():
        seen = kept = 0
        for p in s.groups:
            seen += p.count
            p.kept = min(p.count, int(math.floor(seen * s.share + 0.5)) - kept)
            kept += p.kept
        s.kept = kept
    name = os.path.basename(options.input)
    copies, stay = sum(s.copies for s in sets.values()), sum(s.kept for s in sets.values())
    log(f"{name}: {copies} copies of {len(sets)} kinds of small plants and the like; {stay} stay")
    for s in sorted(sets.values(), key=lambda s: -s.copies):
        log(f"  {s.copies:6d} -> {s.kept:6d}  {s.height:5.2f} units tall, fades {s.fade_start:3.0f} to {s.fade_end:3.0f}"
            f"  {s.name}" + (f"  ({s.why}: stays as it is)" if s.why else ""))
    if not options.output:
        return 0

    # the instance buffers without the others; the groups' counts and places in them
    patches, sizes, contents = [], {}, {}
    in_buffer = defaultdict(list)
    for p in groups:
        if p.at in records:
            in_buffer[(p.geometry.resource, p.buffer)].append(p)
    by_resource = {g.resource: g for g in geometries}
    for (resource, index), members in in_buffer.items():
        body = bytearray()
        members.sort(key=lambda p: (p.offset, p.at))
        end = 0
        for p in members:
            if p.offset < end:
                raise MapError(f"{p.set.name}: groups that share their copies")
            end = p.offset + p.count * RECORD
            p.new_offset = len(body)
            for k in evenly(records[p.at], p.kept):
                body += records[p.at][k]
        old = by_resource[resource].vertex_buffers[index]
        if len(body) != old.size:
            sizes[(resource, by_resource[resource].buffers.index(old))] = len(body)
        contents[(resource, index)] = bytes(body)
    unnamed = 0
    for g in holders:
        for k, b in enumerate(g.buffers):
            if b.kind == "vertex" and b.declaration == DECLARATION and b.size and (g.resource, b.index) not in in_buffer:
                sizes[(g.resource, k)] = 0
                unnamed += b.count
    for p in groups:
        # (a group of no set is never drawn: its copies are not in the new buffers)
        old = bytes(m.tags[p.at:p.at + 8])
        kept = p.kept if p.at in records else 0
        new = struct.pack(">HBBI", kept, old[2], old[3], p.new_offset if kept else 0)
        if new != old:
            patches.append((p.at, new))
    for s in sets.values():
        if options.near != 1.0 and not s.why:
            patches.append((s.at + SET_FADE, struct.pack(">ff", s.fade_start * options.near, s.fade_end * options.near)))
    changed, dropped, dropped_bytes = {}, set(), Counter()
    laid_out = lay_out(m, geometries, sizes, G._shared_tables(m, geometries))
    for g, offsets, length in laid_out:
        part = primary.get(g.resource)
        old = part_data(part) if part is not None else b""
        body = bytearray(length)
        for k, b in enumerate(g.buffers):
            new_size = sizes.get((g.resource, k), b.size)
            if new_size != b.size:
                patches.append((b.descriptor_at, struct.pack(">i", new_size // RECORD)))
                patches.append((b.descriptor_at + 8, struct.pack(">i", new_size)))
            if b.value_at is not None and offsets[k] != b.offset:
                patches.append((b.value_at, struct.pack(">I", 2 << 29 | offsets[k])))
            if part is not None and new_size:
                data = contents.get((g.resource, b.index)) if b.kind == "vertex" else None
                body[offsets[k]:offsets[k] + new_size] = data if data is not None else old[b.offset:b.offset + b.size]
        if part is None:
            continue
        if length == 0:
            dropped.add(g.resource)
        else:
            changed[(part.segment, part.tier)] = bytes(body)

    # what only sets without any copies use
    empty = {s.tag for s in sets.values() if s.kept == 0}
    if options.none:
        # (and the sets no structure of this map has copies of)
        empty |= {tag for tag, group in m.tag_groups.items() if group == "dctr" and tag not in sets}
    theirs = only_plants(m, empty) if empty else set()
    for part in parts:
        if part.resource >= 0 and (m.resource(part.resource)["owner"] & 0xFFFF) in theirs:
            dropped.add(part.resource)
    left = []
    for part in parts:
        if part.resource in dropped:
            dropped_bytes[part.group] += part.length
            patches.append((m.segments.offset(part.segment), struct.pack(">hhii", -1, -1, -1, -1)))
        else:
            left.append(part)
    places = {}
    for at, data in patches:
        for k, value in enumerate(data):
            if places.setdefault(at + k, value) != value:
                raise MapError(f"two changes of the tags at {at + k:#x}")
    written = rebuild_pages(left, pages, changed, salt, options.level)
    file_size, _ = R.write_map(m, left, pages, options, lambda text: None, patches)

    after = R.necessary_bytes(m, {p.resource: p.new_page for p in left if p.tier == 0 and p.resource >= 0},
                              {i: p.size for i, p in enumerate(pages)})
    was = sum(b.size for g in geometries for b in g.vertex_buffers if b.declaration == DECLARATION)
    now = was - sum(by_resource[r].buffers[k].size - n for (r, k), n in sizes.items())
    log(f"  copies {was} -> {now} bytes ({unnamed} copies were in lists no group names); without data now: " + (", ".join(
        f"{R.mb(n)} of {g or 'nothing'}" for g, n in sorted(dropped_bytes.items())) or "nothing") + f"; {written} pages rewritten")
    for (index, _, _, old), (_, _, _, new) in zip(before, after):
        log(f"  zone set {index}: bytes necessary {old} ({R.mb(old)}) -> {new} ({R.mb(new)}), {(old - new) // 1024} KB less")
    log(f"  file {m.size} -> {file_size} bytes")
    if options.report:
        with open(options.report, "w", newline="\n") as out:
            out.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (MapError, h3x_hash.HashError) as error:
        sys.exit(f"h3x_plants: {error}")
