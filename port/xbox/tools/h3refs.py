#!/usr/bin/env python3
"""Walks every tag reference of a Halo 3 map (read from the retail disc image) with the exact
tag layouts of port/data/cache_swap_tables.inc, and finds what the map reaches only through
Forge (the scenario's sandbox palettes) or through palette entries that nothing places.

    h3refs.py <halo3.iso> <map> <cache_swap_tables.inc> <scenario_tag.h> <out_dir>

Hubs: the scenario (scnr), the globals (matg) and the multiplayer globals (mulg). Each of their
top-level fields is a root label; palette entries split into placed / unplaced by the scenario's
placements (palette_index, the first field of s_scenario_object). Every tag gets the set of
labels it is reachable from, without passing back through a hub. Writes:
  <map>_labels.csv   tag, group, resident bytes, labels
  <map>_drop.csv     tags reachable only from droppable labels (Forge, unplaced palette entries)
and prints a summary (texture bytes from <map>_policy.csv when present)."""

import csv
import os
import re
import struct
import sys
from collections import defaultdict, deque

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import iso_get  # noqa: E402
from h3tags import Map  # noqa: E402

SKIP, S16, S32, S64, REF, DATA, BLOCK, INTEROP, POINTER, INLINE, HS = range(1, 12)
WIDTH = {SKIP: 1, S16: 2, S32: 4, S64: 8, REF: 16, DATA: 20, BLOCK: 12, INTEROP: 12, POINTER: 4, HS: 4}


def load_tables(path):
    text = open(path, encoding="latin-1").read()
    ops_part = text[text.index("k_tag_swap_ops[]"):text.index("k_tag_swap_structs[]")]
    structs_part = text[text.index("k_tag_swap_structs[]"):text.index("k_tag_swap_groups[]")]
    groups_part = text[text.index("k_tag_swap_groups[]"):text.index("k_tag_resource_swap_types[]")]
    ops = [(int(a), int(b), int(c)) for a, b, c in re.findall(r"\{\s*(\d+),\s*(\d+)u,\s*(\d+)u\s*\}", ops_part)]
    structs, names = [], []
    for size, first, count, idx, name in re.findall(
            r"\{\s*0x([0-9a-f]+)u,\s*(\d+)u,\s*(\d+)u\s*\},\s*//\s*\[(\d+)\]\s*(\S+)", structs_part):
        assert int(idx) == len(structs)
        structs.append((int(size, 16), int(first), int(count)))
        names.append(name.replace("TagTool.Tags.Definitions.", ""))
    groups = {}
    for fourcc, idx in re.findall(r"\{\s*0x([0-9a-f]+)u,\s*(\d+)u\s*\}", groups_part):
        groups[struct.pack(">I", int(fourcc, 16)).decode("latin-1")] = int(idx)
    return ops, structs, names, groups


def scenario_fields(header_path):
    """Field offsets of struct scenario from include/scenario/scenario_tag.h."""
    text = open(header_path, encoding="latin-1").read()
    body = text[text.index("struct scenario\n{"):]
    body = body[body.index("{") + 1:body.index("\n};")]
    sizes = {"short": 2, "unsigned short": 2, "long": 4, "unsigned long": 4, "float": 4, "s_tag_block": 12,
             "s_tag_reference": 16, "s_tag_data": 20, "char": 1}
    off, out = 0, {}
    for line in body.splitlines():
        line = line.split("//")[0].strip().rstrip(";")
        if not line:
            continue
        m = re.match(r"(.+?)\s+(\w+)(?:\[(\d+)\])?$", line)
        typ, name, count = m.group(1), m.group(2), int(m.group(3) or 1)
        size = 12 if typ.startswith("c_typed_tag_block") else sizes[typ]
        out[off] = (name, typ, count)
        off += size * count
    return out, off


class Walker:
    def __init__(self, m, ops, structs, names, groups, inst):
        self.m, self.ops, self.structs, self.names, self.groups, self.inst = m, ops, structs, names, groups, inst
        self.salt = {i: s for i, s in inst}
        self.has_refs = {}

    def refs_inside(self, si, stack=()):
        """Does struct si (or anything it points to) hold a tag reference? (prunes the walk)"""
        if si in self.has_refs:
            return self.has_refs[si]
        if si in stack:
            return False
        size, first, count = self.structs[si]
        found = False
        for kind, cnt, arg in self.ops[first:first + count]:
            if kind == REF or (kind in (BLOCK, INTEROP, POINTER, INLINE) and self.refs_inside(arg, stack + (si,))):
                found = True
                break
        self.has_refs[si] = found
        return found

    def flat(self, si, stack=()):
        """True when struct si owns nothing outside itself (no blocks, data, interops or pointers)."""
        key = ("flat", si)
        if key in self.has_refs:
            return self.has_refs[key]
        if si in stack:
            return True
        size, first, count = self.structs[si]
        result = True
        for kind, cnt, arg in self.ops[first:first + count]:
            if kind in (BLOCK, DATA, INTEROP, POINTER) or (kind == INLINE and not self.flat(arg, stack + (si,))):
                result = False
                break
        self.has_refs[key] = result
        return result

    def owned(self, si, off, seen):
        """Bytes struct si at buffer offset off owns outside itself: block elements, tag data, interop and
        pointer targets, each counted once (seen holds buffer offsets already counted)."""
        t = self.m.t
        size, first, count = self.structs[si]
        cur, total = off, 0
        for kind, cnt, arg in self.ops[first:first + count]:
            if kind == BLOCK:
                bcount, baddr = struct.unpack_from(">iI", t, cur)
                esize = self.structs[arg][0]
                if bcount > 0 and baddr and esize:
                    bo = self.m.at(baddr, bcount * esize)
                    if bo is not None and bo not in seen:
                        seen.add(bo)
                        total += bcount * esize
                        if not self.flat(arg):
                            for k in range(bcount):
                                total += self.owned(arg, bo + k * esize, seen)
                cur += 12
            elif kind == DATA:
                dsize, daddr = struct.unpack_from(">i8xI", t, cur)
                if dsize > 0 and daddr:
                    do = self.m.at(daddr, dsize)
                    if do is not None and do not in seen:
                        seen.add(do)
                        total += dsize
                cur += 20
            elif kind == INLINE:
                esize = self.structs[arg][0]
                if not self.flat(arg):
                    for k in range(cnt):
                        total += self.owned(arg, cur + k * esize, seen)
                cur += esize * cnt
            elif kind in (INTEROP, POINTER):
                va = struct.unpack_from(">I", t, cur)[0]
                tsize = self.structs[arg][0]
                if va and tsize:
                    o = self.m.at(va, tsize)
                    if o is not None and o not in seen:
                        seen.add(o)
                        total += tsize + self.owned(arg, o, seen)
                cur += WIDTH[kind]
            else:
                cur += WIDTH[kind] * cnt
        return total

    def target(self, group, index):
        if index == 0xFFFFFFFF:
            return None
        ti, salt = index & 0xFFFF, index >> 16
        if self.salt.get(ti) != salt:
            return None
        return ti

    def walk(self, si, off, emit, top=None, depth=0, seen=None, elem=None, sub=None):
        """Calls emit(top_field_offset, target_index, top_element, sub) for every reference inside struct si at
        buffer offset off: top_element is the element of the top-level block it is under, sub the struct of the
        second level (the block or struct directly under that element) or of the top element itself."""
        if seen is None:
            seen = set()
        t = self.m.t
        size, first, count = self.structs[si]
        cur = off
        for kind, cnt, arg in self.ops[first:first + count]:
            here = top if depth else cur - off
            if kind == REF:
                for k in range(cnt):
                    p = cur + 16 * k
                    group, index = struct.unpack_from(">4sxxxxxxxxI", t, p)
                    ti = self.target(group, index)
                    if ti is not None:
                        emit(here, ti, elem, sub if sub is not None else si)
                cur += 16 * cnt
            elif kind == BLOCK:
                bcount, baddr = struct.unpack_from(">iI", t, cur)
                esize = self.structs[arg][0]
                if bcount > 0 and baddr and esize and self.refs_inside(arg):
                    bo = self.m.at(baddr, bcount * esize)
                    if bo is not None and (bo, arg) not in seen:
                        seen.add((bo, arg))
                        for k in range(bcount):
                            self.walk(arg, bo + k * esize, emit, here, depth + 1, seen,
                                      k if depth == 0 else elem, arg if depth == 1 else sub)
                cur += 12
            elif kind == INLINE:
                esize = self.structs[arg][0]
                if self.refs_inside(arg):
                    for k in range(cnt):
                        self.walk(arg, cur + k * esize, emit, here, depth + 1, seen, elem,
                                  arg if depth == 1 else sub)
                cur += esize * cnt
            elif kind in (INTEROP, POINTER):
                va = struct.unpack_from(">I", t, cur)[0]
                if va and self.refs_inside(arg):
                    o = self.m.at(va, self.structs[arg][0])
                    if o is not None and (o, arg) not in seen:
                        seen.add((o, arg))
                        self.walk(arg, o, emit, here, depth + 1, seen, elem, arg if depth == 1 else sub)
                cur += WIDTH[kind]
            else:
                cur += WIDTH[kind] * cnt
        return cur - off


def main():
    iso, map_name, tables_path, scen_header, out_dir = sys.argv[1:6]
    ops, structs, names, groups = load_tables(tables_path)
    fields, scen_size = scenario_fields(scen_header)
    with open(iso, "rb") as f:
        _, files = iso_get.entries(f)
        hit = [e for e in files if e[0].lower() == f"maps/{map_name.lower()}.map"][0]
        m = Map(f, hit[1], hit[2])
        tags = m.tags()  # [index, group, name, va, bytes]
    by_index = {t[0]: t for t in tags}
    o = m.at(m.tags_header, 0x28)
    inst_count, inst_va = struct.unpack_from(">iI", m.t, o + 8)
    io = m.at(inst_va, inst_count * 8)
    inst = [(i, struct.unpack_from(">H", m.t, io + i * 8 + 2)[0]) for i in range(inst_count)]
    w = Walker(m, ops, structs, names, groups, inst)
    # the decomp's struct ends at chud_references (0x7a0); the retail tag (the tables) has 0x18 more after it
    at = {name: off for off, (name, typ, cnt) in fields.items()}
    for name, want in (("structure_bsps", 0x14), ("sandbox_vehicles", 0x1e8), ("decal_palette", 0x35c),
                       ("crates", 0x5dc - 0x5dc + 0x5dc) if False else ("spawn_data", 0x5cc), ("chud_references", 0x794)):
        if at.get(name) != want:
            sys.exit(f"scenario_tag.h: {name} at {at.get(name)}, expected {want:#x}")
    if scen_size > structs[groups["scnr"]][0]:
        sys.exit(f"scenario_tag.h gives {scen_size:#x} bytes, more than the tables' {structs[groups['scnr']][0]:#x}")
    scen_size = structs[groups["scnr"]][0]

    # every tag's outgoing references (by top-level field of its root struct)
    edges = {}
    edges_by_field = {}
    exact = {}
    unknown_groups = set()
    for idx, group, name, va, size in tags:
        si = groups.get(group)
        if si is None:
            unknown_groups.add(group)
            continue
        off = m.at(va, structs[si][0])
        if off is None:
            continue
        out, by_field = set(), defaultdict(set)
        is_hub = group in ("matg", "mulg")

        def emit(top, ti, elem, sub, out=out, by_field=by_field, is_hub=is_hub):
            out.add(ti)
            by_field[(top, elem, sub) if is_hub else top].add(ti)
        w.walk(si, off, emit)
        out.discard(idx)
        edges[idx] = out
        edges_by_field[idx] = by_field
        exact[idx] = structs[si][0] + w.owned(si, off, {off})

    # exact sizes replace the gap estimate; what no tag owns is reported
    owned_total = sum(exact.values())
    for t in tags:
        t.append(t[4])          # t[5] = gap estimate
        t[4] = exact.get(t[0], t[4])
    print(f"== exact sizes: tags own {owned_total / 2**20:.2f} MB of the {m.total / 2**20:.2f} MB tag section "
          f"({(m.total - owned_total) / 2**20:.2f} MB owned by no tag: alignment, tag index, names, interop tables)")

    hubs = {t[0]: t[1] for t in tags if t[1] in ("scnr", "matg", "mulg")}
    scnr = next(i for i, g in hubs.items() if g == "scnr")

    # root labels: top-level fields of each hub; scenario palettes split by placement
    roots = defaultdict(set)
    soff = m.at(by_index[scnr][3], scen_size)
    name_at = {off: name for off, (name, typ, cnt) in fields.items()}
    palette_of = {}
    for off, (name, typ, cnt) in fields.items():
        if name.endswith("_palette"):
            palette_of[name] = off
    placed_counts = {}
    for inst_name, pal_name in (("scenery", "scenery_palette"), ("bipeds", "biped_palette"),
                                ("vehicles", "vehicle_palette"), ("equipment", "equipment_palette"),
                                ("weapons", "weapon_palette"), ("machines", "machine_palette"),
                                ("terminals", "terminal_palette"), ("controls", "control_palette"),
                                ("sound_scenery", "sound_scenery_palette"), ("giants", "giant_palette"),
                                ("effect_scenery", "effect_scenery_palette"), ("light_volumes", "light_volume_palette"),
                                ("crates", "crate_palette"), ("creatures", "creature_palette"),
                                ("decals", "decal_palette")):
        ioff = next(o2 for o2, (n2, _, _) in fields.items() if n2 == inst_name)
        poff = palette_of[pal_name]
        # the instance block's element struct, from the scenario's own ops
        si_scnr = groups["scnr"]
        size, first, count = structs[si_scnr]
        cur, elem = 0, None
        for kind, cnt, arg in ops[first:first + count]:
            if cur == ioff and kind == BLOCK:
                elem = arg
            cur += structs[arg][0] * cnt if kind == INLINE else WIDTH.get(kind, 0) * cnt
        icount, iaddr = struct.unpack_from(">iI", m.t, soff + ioff)
        used = defaultdict(int)
        if icount > 0 and elem is not None:
            esize = structs[elem][0]
            ib = m.at(iaddr, icount * esize)
            for k in range(icount):
                used[struct.unpack_from(">h", m.t, ib + k * esize)[0]] += 1
        pcount, paddr = struct.unpack_from(">iI", m.t, soff + poff)
        pb = m.at(paddr, max(0, pcount) * 0x30) if pcount > 0 else None
        for k in range(pcount if pb is not None else 0):
            group, index = struct.unpack_from(">4sxxxxxxxxI", m.t, pb + k * 0x30)
            ti = w.target(group, index)
            if ti is None:
                continue
            state = "placed" if used.get(k) else "unplaced"
            roots[f"scnr.{pal_name}:{state}"].add(ti)
            placed_counts[ti] = placed_counts.get(ti, 0) + used.get(k, 0)
    for top, targets in edges_by_field[scnr].items():
        name = name_at.get(top, f"+{top:#x}")
        if name.endswith("_palette"):
            continue  # done above, entry by entry
        roots[f"scnr.{name}"] |= targets
    for hub, g in hubs.items():
        if g == "scnr":
            continue
        si = groups[g]
        size, first, count = structs[si]
        # name each top-level field by its offset and, for blocks, the element struct
        labels, cur = {}, 0
        for kind, cnt, arg in ops[first:first + count]:
            if kind in (BLOCK, INTEROP, POINTER):
                labels[cur] = names[arg].split(".", 1)[-1]
            cur += structs[arg][0] * cnt if kind == INLINE else WIDTH.get(kind, 0) * cnt
        for (top, elem, sub), targets in edges_by_field[hub].items():
            top_name = labels.get(top, "reference")
            label = f"{g}+{top:#05x} {top_name}"
            # player representations and the multiplayer blocks: split by entry / sub-block
            if top_name.endswith("PlayerRepresentationBlock") and elem is not None:
                label += f"[{elem}]"
            if g == "mulg" and sub is not None:
                label += " > " + names[sub].split(".")[-1]
            roots[label] |= targets - set(hubs)

    # reachability per label, without passing back through a hub
    label_sets = defaultdict(set)
    for label, start in roots.items():
        seen = set()
        queue = deque(t for t in start if t not in hubs)
        while queue:
            t = queue.popleft()
            if t in seen:
                continue
            seen.add(t)
            for n in edges.get(t, ()):
                if n not in seen and n not in hubs:
                    queue.append(n)
        for t in seen:
            label_sets[t].add(label)

    tex = defaultdict(int)
    policy_csv = os.path.join(out_dir, f"{map_name}_policy.csv")
    if os.path.exists(policy_csv):
        for r in csv.DictReader(open(policy_csv)):
            tex[r["tag"]] += int(r["b_bytes"])

    def droppable(label):
        return label.startswith("scnr.sandbox_") or label.endswith(":unplaced")

    drop = [t for t in tags if t[0] not in hubs and label_sets.get(t[0]) and all(droppable(l) for l in label_sets[t[0]])]
    orphans = [t for t in tags if t[0] not in hubs and not label_sets.get(t[0])]
    with open(os.path.join(out_dir, f"{map_name}_labels.csv"), "w", newline="") as fo:
        cw = csv.writer(fo)
        cw.writerow(["index", "group", "name", "bytes", "texture_bytes", "placed", "labels"])
        for t in sorted(tags, key=lambda t: (t[1], t[2])):
            cw.writerow([t[0], t[1], t[2], t[4], tex.get(t[2], 0), placed_counts.get(t[0], 0),
                         " | ".join(sorted(label_sets.get(t[0], ())))])
    with open(os.path.join(out_dir, f"{map_name}_drop.csv"), "w", newline="") as fo:
        cw = csv.writer(fo)
        cw.writerow(["index", "group", "name", "bytes", "texture_bytes", "labels"])
        for t in sorted(drop, key=lambda t: -(t[4] + tex.get(t[2], 0))):
            cw.writerow([t[0], t[1], t[2], t[4], tex.get(t[2], 0), " | ".join(sorted(label_sets[t[0]]))])

    mb = lambda n: f"{n / 2 ** 20:6.2f} MB"
    # how the tags no hub reaches are held: from the resource tables (zone, play), the sound gestalt (ugh!),
    # or by nothing at all (found by name, or left over by the cache builder)
    orphan_ids = {t[0] for t in orphans}
    for g in ("zone", "play", "ugh!"):
        start = [t[0] for t in tags if t[1] == g]
        seen, queue = set(), deque(start)
        while queue:
            x = queue.popleft()
            if x in seen:
                continue
            seen.add(x)
            queue.extend(n for n in edges.get(x, ()) if n not in seen and n not in hubs)
        covered = (seen & orphan_ids) - set(start)
        print(f"   tags no hub reaches, reached from {g}: {len(covered)} of {len(orphan_ids)} "
              f"({mb(sum(by_index[t][4] for t in covered))} resident)")
    referenced = set().union(*edges.values()) if edges else set()
    nothing = [t for t in orphans if t[0] not in referenced]
    print(f"   tags no tag references at all: {len(nothing)} ({mb(sum(t[4] for t in nothing))} resident, "
          f"{mb(sum(tex.get(t[2], 0) for t in nothing))} textures)")
    # each unreferenced root and how much hangs off it (tags no hub reaches)
    reach_of = {}
    for t in nothing:
        seen, queue = set(), deque([t[0]])
        while queue:
            x = queue.popleft()
            if x in seen:
                continue
            seen.add(x)
            queue.extend(n for n in edges.get(x, ()) if n not in seen and n not in hubs and n in orphan_ids)
        reach_of[t[0]] = seen
    by_group = defaultdict(lambda: [0, set()])
    for t in nothing:
        by_group[t[1]][0] += 1
        by_group[t[1]][1] |= reach_of[t[0]]
    for g, (c, s) in sorted(by_group.items(), key=lambda kv: -len(kv[1][1])):
        ex = [x[2] for x in nothing if x[1] == g][:4]
        print(f"     roots {g:5} {c:3d}: hold {len(s):5d} tags {mb(sum(by_index[x][4] for x in s))} resident "
              f"{mb(sum(tex.get(by_index[x][2], 0) for x in s))} textures  e.g. {', '.join(ex)}")
    edge_total = sum(len(v) for v in edges.values())
    print(f"== {map_name}: {len(tags)} tags, {edge_total} references walked; groups without a layout: "
          f"{sorted(unknown_groups) or 'none'}; unreached by any hub: {len(orphans)} tags")
    print(f"   droppable (only Forge or unplaced palette entries): {len(drop)} tags, "
          f"{mb(sum(t[4] for t in drop))} resident, {mb(sum(tex.get(t[2], 0) for t in drop))} of stage-B textures")
    groups_drop = defaultdict(lambda: [0, 0, 0])
    for t in drop:
        groups_drop[t[1]][0] += 1
        groups_drop[t[1]][1] += t[4]
        groups_drop[t[1]][2] += tex.get(t[2], 0)
    for g, (c, b, x) in sorted(groups_drop.items(), key=lambda kv: -(kv[1][1] + kv[1][2]))[:14]:
        print(f"     {g:5} {c:5d} tags {mb(b)} resident {mb(x)} textures")
    print("\n   objects in the palettes:")
    obj_groups = ("vehi", "weap", "eqip", "bipd", "bloc", "mach", "ctrl", "scen", "crea", "gint", "efsc", "ssce", "term")
    for state in ("placed", "unplaced", "sandbox"):
        rows = []
        for t in tags:
            ls = label_sets.get(t[0], set())
            if t[1] not in obj_groups:
                continue
            direct = [l for l in roots if t[0] in roots[l]]
            if state == "placed" and any(l.endswith(":placed") for l in direct):
                rows.append(t)
            elif state == "unplaced" and any(l.endswith(":unplaced") for l in direct) and not any(l.endswith(":placed") for l in direct):
                rows.append(t)
            elif state == "sandbox" and any(l.startswith("scnr.sandbox_") for l in direct) and not any(":" in l for l in direct):
                rows.append(t)
        kept = [t for t in rows if t not in drop]
        print(f"   {state:8} {len(rows):4d} object tags ({len(rows) - len(kept)} droppable)")
        for t in sorted(rows, key=lambda t: (t[1], t[2])):
            if state == "placed" and t[1] not in ("vehi", "weap", "eqip"):
                continue
            mark = "drop" if t in drop else "keep"
            other = sorted(l for l in label_sets.get(t[0], ()) if not droppable(l))[:2]
            print(f"     {mark} {t[1]} {placed_counts.get(t[0], 0):3d}x {t[2]}" + (f"   (also: {', '.join(other)})" if mark == "keep" and state != "placed" else ""))
    print("\n   labels by exclusive reach (tags only that label reaches):")
    excl = defaultdict(lambda: [0, 0, 0])
    for t in tags:
        ls = label_sets.get(t[0], set())
        if len(ls) == 1:
            l = next(iter(ls))
            excl[l][0] += 1
            excl[l][1] += t[4]
            excl[l][2] += tex.get(t[2], 0)
    for l, (c, b, x) in sorted(excl.items(), key=lambda kv: -(kv[1][1] + kv[1][2]))[:40]:
        print(f"     {c:5d} tags {mb(b)} resident {mb(x)} textures  {l}")
    # cumulative cut scenarios: labels removed (or some of a label's direct targets), then reachability again
    def kept_with(drop_label, drop_direct):
        start = set()
        for label, targets in roots.items():
            if drop_label(label):
                continue
            start |= {t for t in targets if not drop_direct(label, by_index[t])}
        seen, queue = set(), deque(t for t in start if t not in hubs)
        while queue:
            t = queue.popleft()
            if t in seen:
                continue
            seen.add(t)
            for n in edges.get(t, ()):
                if n not in seen and n not in hubs:
                    queue.append(n)
        return seen

    objects = ("vehi", "weap", "eqip", "proj")
    stages = [
        ("A  Forge palettes + palette entries nothing places",
         lambda l: droppable(l), lambda l, t: False),
        ("B  + custom-game weapon/vehicle options fixed to the map's own",
         lambda l: droppable(l) or "GameVariantWeapon" in l or "GameVariantVehicle" in l,
         lambda l, t: "MultiplayerConstant" in l and t[1] in objects),
        ("C  + Spartans only (no Elite player model)",
         lambda l: droppable(l) or "GameVariantWeapon" in l or "GameVariantVehicle" in l
         or l.endswith("PlayerRepresentationBlock[3]"),
         lambda l, t: "MultiplayerConstant" in l and t[1] in objects),
        ("D  + no Forge mode (Monitor, editor gizmo)",
         lambda l: droppable(l) or "GameVariantWeapon" in l or "GameVariantVehicle" in l
         or l.endswith("PlayerRepresentationBlock[3]") or l.endswith("PlayerRepresentationBlock[5]"),
         lambda l, t: ("MultiplayerConstant" in l and t[1] in objects)
         or ("MultiplayerRuntimeBlock > MultiplayerRuntimeBlock" in l and t[2].split("\\")[-1] in ("monitor_editor", "editor_gizmo"))),
    ]
    reachable = {t for t, ls in label_sets.items() if ls}
    total_res = sum(by_index[t][4] for t in reachable)
    total_tex = sum(tex.get(by_index[t][2], 0) for t in reachable)
    print(f"\n   cut scenarios (cumulative; reachable now {len(reachable)} tags, {mb(total_res)} resident, "
          f"{mb(total_tex)} stage-B textures):")
    stage_drop = {}
    for label, dl, dd in stages:
        kept = kept_with(dl, dd)
        gone = reachable - kept
        stage_drop[label[0]] = gone
        res = sum(by_index[t][4] for t in gone)
        tx = sum(tex.get(by_index[t][2], 0) for t in gone)
        print(f"     {label:66} -{len(gone):5d} tags  -{mb(res)} resident  -{mb(tx)} textures"
              f"   -> {mb(total_res - res)} / {mb(total_tex - tx)}")
    with open(os.path.join(out_dir, f"{map_name}_drop_stages.csv"), "w", newline="") as fo:
        cw = csv.writer(fo)
        cw.writerow(["stage", "index", "group", "name", "bytes", "texture_bytes"])
        done = set()
        for label, _, _ in stages:
            for t in sorted(stage_drop[label[0]] - done, key=lambda t: by_index[t][2]):
                cw.writerow([label[0], t, by_index[t][1], by_index[t][2], by_index[t][4], tex.get(by_index[t][2], 0)])
            done |= stage_drop[label[0]]
    last = stage_drop["D"]
    print("     object tags gone by stage D:", ", ".join(sorted(by_index[t][2].split("\\")[-1] for t in last
                                                                   if by_index[t][1] in ("vehi", "weap", "eqip", "bipd"))))

    # what each player representation and multiplayer sub-block points at directly
    print("\n   direct references of the player representations and multiplayer sub-blocks:")
    for label in sorted(roots):
        if "PlayerRepresentationBlock[" in label or label.startswith("mulg"):
            direct = sorted(roots[label], key=lambda t: by_index[t][2])
            limit = 8 if "EventBlock" in label else 60
            shown = ", ".join(f"{by_index[t][1]}:{by_index[t][2].split(chr(92))[-1]}" for t in direct[:limit])
            print(f"     {label}: {len(direct)} tags: {shown}{' ...' if len(direct) > limit else ''}")


if __name__ == "__main__":
    main()
