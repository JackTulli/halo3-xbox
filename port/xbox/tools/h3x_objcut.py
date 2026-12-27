#!/usr/bin/env python3
"""Objects cut out of a multiplayer map (h3x_resources.py --cut, --cut-list, --repoint, --cut-outside; ../tools64 uses
this file too). What a cut object loses:

  - every placement of it, of any of the scenario's fourteen placement kinds (scenery, bipeds, vehicles, equipment,
    weapons, machines, terminals, controls, sound scenery, giants, effect scenery, light volumes, crates, creatures):
    the placement's palette index becomes -1, which the game reads as "nothing placed here"
    (scenario_object_get_palette_entry returns none and the object is not made);
  - its entries in Forge's lists (the scenario's seven sandbox blocks at +0x1e8, 0x30 bytes an entry: a tag reference
    first): the kept entries move up and the count shrinks, so Forge does not offer what has no data;
  - the data of every resource of the tags only cut objects lead to (render models, textures, animations: the tag
    graph as h3x_textures.tag_references walks it, from every tag nothing else references, with the scenario's own
    references to the cut tags left out): no page, nothing read, no room in the page cache.

The tags themselves stay in the tag section (its pointers are not all described by the swap tables, so nothing in it
moves: h3x_tagpack.py); the scenario's palette entries keep naming them (as --unplace leaves them). On a console of
64 MB the tag section is paged (nx_pager.c): a tag nothing touches stays on the hard disk and takes no memory, so the
collision and physics models of a cut object cost no memory once nothing is placed.

--repoint GLOB=TAG: every palette and sandbox reference to a tag whose name matches GLOB names TAG instead (same
group; TAG must be in the map): one fusion coil for all of them, say. The tags no longer named lose their data as above.

--cut-outside MARGIN: the play space is the box around every weapon, equipment, vehicle and the multiplayer markers
(objects\\multi\\...: spawn points, objectives) placed, grown by MARGIN world units on every side; a placement of a
scenery, crate, machine, sound scenery, effect scenery, light volume, giant or creature outside it is cut as above
(its tag loses its data only if none of its placements is left). --keep GLOB names what stays wherever it is.

--cut-forge-only GLOB: as --cut, for objects that only Forge offers (vehicles and equipment no game type places). The
multiplayer globals (multiplayer_globals.mulg) name every vehicle and the equipment's deployed objects, so a plain
--cut of one takes its Forge entry but keeps its data; here the globals' references to every matching tag are left out
of the walk as the scenario's are, and an AI character's (generic.char names every vehicle). Two kinds of reference become none (handle -1, as in a retail map's selections of
the vehicles it does not hold) so that nothing can make
one without data: the globals' vehicle selections (what a game type's vehicle set swaps placed vehicles for: a set
that would bring a cut vehicle places nothing there) and a kept model's variant objects (the Warthog's Gauss turret
is the object of its "gauss" variant, which only the Gauss Warthog uses: a Warthog made with it has no turret). The
tags themselves stay; a map variant saved elsewhere with such a vehicle on this map would place one without data.

Every kind's block and element size is checked against the swap tables (port/data/cache_swap_tables.inc) first.
"""

import fnmatch
import os
import struct
from collections import Counter, defaultdict

# name, placements block, palette block, element size (checked against the tables)
KINDS = (("scenery", 0xBC, 0xC8, 0xB4), ("bipeds", 0xD4, 0xE0, 0x74), ("vehicles", 0xEC, 0xF8, 0xA8),
         ("equipment", 0x104, 0x110, 0x8C), ("weapons", 0x11C, 0x128, 0xA8), ("machines", 0x140, 0x14C, 0x70),
         ("terminals", 0x158, 0x164, 0x60), ("controls", 0x170, 0x17C, 0x64), ("sound scenery", 0x188, 0x194, 0x70),
         ("giants", 0x1A0, 0x1AC, 0x84), ("effect scenery", 0x1B8, 0x1C4, 0x54), ("light volumes", 0x1D0, 0x1DC, 0x8C),
         ("crates", 0x5E8, 0x5F4, 0xB0), ("creatures", 0x628, 0x634, 0x54))
SANDBOX = 0x1E8
SANDBOX_LISTS = ("vehicles", "weapons", "equipment", "scenery", "machines", "crates", "sound scenery")
PALETTE_ENTRY = 0x30
# placements that make the play space, and kinds --cut-outside may take
PLAY_KINDS = ("weapons", "equipment", "vehicles")
OUTSIDE_KINDS = ("scenery", "crates", "machines", "sound scenery", "effect scenery", "light volumes", "giants",
                 "creatures")


class CutError(Exception):
    pass


def add_arguments(parser):
    parser.add_argument("--cut", action="append", default=[], metavar="GLOB",
                        help="64 MB: objects whose tag name matches are cut out of the map: no placement of any kind, "
                             "no Forge entry, no data for the resources only they lead to (h3x_objcut.py; may be "
                             "repeated)")
    parser.add_argument("--cut-list", action="append", default=[], metavar="FILE",
                        help="as --cut for every name or pattern in FILE (one a line, '#' starts a comment)")
    parser.add_argument("--repoint", action="append", default=[], metavar="GLOB=TAG",
                        help="palette and Forge references to tags matching GLOB name TAG instead (same group): "
                             "--repoint 'objects\\gear\\*\\fusion_coil_*=objects\\gear\\human\\military\\fusion_coil\\fusion_coil'")
    parser.add_argument("--cut-outside", type=float, default=None, metavar="MARGIN",
                        help="cut the scenery, crates, machines, sound scenery, effect scenery, light volumes, giants "
                             "and creatures placed outside the play space (the box of the weapons, equipment, vehicles "
                             "and multiplayer markers placed, grown by MARGIN world units)")
    parser.add_argument("--keep", action="append", default=[], metavar="GLOB",
                        help="never cut by --cut-outside (and wins over --cut)")
    parser.add_argument("--cut-forge-only", action="append", default=[], metavar="GLOB",
                        help="as --cut, for objects no game type places that only Forge offers (vehicles): the "
                             "multiplayer globals' references to them (multiplayer_globals.mulg names every vehicle) "
                             "are left out of the walk too, so their data goes; the tags and those references stay")


def wanted(options):
    return bool(options.cut or options.cut_list or options.repoint or options.cut_outside is not None
                or getattr(options, "cut_forge_only", None))


def _check_sizes(m):
    """the fourteen kinds' element sizes and the sandbox lists' from the swap tables' scenario layout"""
    import h3refs
    ops, structs, names, groups = h3refs.load_tables(os.path.join(os.environ.get("H3X_PORT_DATA") or os.path.normpath(
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data")), "cache_swap_tables.inc"))
    size, first, count = structs[groups["scnr"]]
    sizes, cur = {}, 0
    for kind, cnt, arg in ops[first:first + count]:
        if kind == h3refs.INLINE:
            cur += structs[arg][0] * cnt
            continue
        if kind == h3refs.BLOCK:
            sizes[cur] = structs[arg][0]
        cur += h3refs.WIDTH[kind] * cnt
    for label, placed_at, palette_at, esize in KINDS:
        if sizes.get(placed_at) != esize or sizes.get(palette_at) != PALETTE_ENTRY:
            raise CutError(f"the scenario's {label} are not where this tool expects them (+{placed_at:#x}: "
                           f"{sizes.get(placed_at)}, palette +{palette_at:#x}: {sizes.get(palette_at)})")
    for k in range(len(SANDBOX_LISTS)):
        if sizes.get(SANDBOX + 12 * k) != PALETTE_ENTRY:
            raise CutError(f"the scenario's sandbox list {k} is not where this tool expects it")


def _match(name, patterns):
    name = name.lower()
    return any(fnmatch.fnmatchcase(name, p.lower()) for p in patterns)


def plan(m, options, log):
    """Returns (the tags only cut objects lead to, the patches of the tag section)."""
    import h3x_textures
    scenario = next((tag for tag, group in m.tag_groups.items() if group == "scnr"), None)
    if scenario is None:
        return set(), []
    _check_sizes(m)
    s = m.at(m.tag_addresses[scenario], 0x700)
    forge_only = list(getattr(options, "cut_forge_only", None) or [])
    patterns = list(options.cut) + forge_only
    for path in options.cut_list:
        with open(path, encoding="utf-8") as f:
            patterns += [line.split("#", 1)[0].strip() for line in f if line.split("#", 1)[0].strip()]
    keep = list(options.keep)
    # (a name can be several tags, one a group: the object and its physics model share theirs)
    by_name = defaultdict(dict)
    for tag, name in m.tag_names.items():
        by_name[name.lower()][m.tag_groups.get(tag)] = tag
    repoints = []
    for text in options.repoint:
        glob, target = text.rsplit("=", 1)
        if target.lower() not in by_name:
            # (one args file for every map: a map without the target keeps its own)
            log(f"--repoint: {target} is not in the map: {glob} left as it is")
            continue
        repoints.append((glob, by_name[target.lower()]))

    def repoint_target(tag, name):
        """The tag an entry naming tag (called name) names after --repoint: its own when no --repoint takes it, or the
        target has no tag of its group."""
        for glob, targets in repoints:
            if name and _match(name, [glob]):
                return targets.get(m.tag_groups.get(tag), tag)
        return tag

    def name_of(handle):
        return m.tag_names.get(handle & 0xFFFF, "") if handle != 0xFFFFFFFF else ""

    patches = []
    # each kind's palette: names; placements: (offset, palette index, position)
    kinds = {}
    for label, placed_at, palette_at, esize in KINDS:
        palette = m.block(s + palette_at, PALETTE_ENTRY)
        placed = m.block(s + placed_at, esize)
        entries = [(palette.offset(i), m.u32(palette.offset(i) + 12)) for i in range(palette.count)]
        rows = [(placed.offset(i),) + struct.unpack_from(">h", m.tags, placed.offset(i)) +
                (struct.unpack_from(">3f", m.tags, placed.offset(i) + 8),) for i in range(placed.count)]
        kinds[label] = (entries, rows)

    # --repoint: palette entries (and the sandbox's below) name the target instead
    gone = set()      # tags no longer named by what was repointed
    for label, (entries, rows) in kinds.items():
        for i, (at, handle) in enumerate(entries):
            name = name_of(handle)
            target = repoint_target(handle & 0xFFFF, name)
            if target == handle & 0xFFFF:
                continue
            patches.append((at + 12, struct.pack(">I", _handle(m, target))))
            gone.add(handle & 0xFFFF)
            entries[i] = (at, _handle(m, target))
            log(f"--repoint: the {label} palette's {name.split(chr(92))[-1]} is now "
                f"{m.tag_names[target].split(chr(92))[-1]} ({sum(1 for r in rows if r[1] == i)} placed)")

    # the play space
    box = None
    if options.cut_outside is not None:
        points = []
        for label, (entries, rows) in kinds.items():
            for at, index, position in rows:
                if not 0 <= index < len(entries):
                    continue
                name = name_of(entries[index][1]).lower()
                if label in PLAY_KINDS or name.startswith("objects\\multi\\"):
                    points.append(position)
        if points:
            lo = [min(p[k] for p in points) - options.cut_outside for k in range(3)]
            hi = [max(p[k] for p in points) + options.cut_outside for k in range(3)]
            box = (lo, hi)
            log(f"--cut-outside: the play space {lo[0]:.1f}..{hi[0]:.1f}, {lo[1]:.1f}..{hi[1]:.1f}, "
                f"{lo[2]:.1f}..{hi[2]:.1f} (from {len(points)} placements, margin {options.cut_outside})")

    # placements cut
    cut_counts = defaultdict(Counter)
    left = Counter()      # tag -> placements of it that stay
    cut_tags = set()
    for label, (entries, rows) in kinds.items():
        for at, index, position in rows:
            if not 0 <= index < len(entries):
                continue
            handle = entries[index][1]
            name = name_of(handle)
            tag = handle & 0xFFFF
            if not name or _match(name, keep):
                left[tag] += 1
                continue
            outside = box is not None and label in OUTSIDE_KINDS and any(
                not box[0][k] <= position[k] <= box[1][k] for k in range(3))
            if _match(name, patterns) or outside:
                patches.append((at, struct.pack(">h", -1)))
                cut_counts[label][name.split(chr(92))[-1] + (" (outside)" if outside and not _match(name, patterns) else "")] += 1
                cut_tags.add(tag)
            else:
                left[tag] += 1
    for label in kinds:
        if cut_counts[label]:
            log(f"--cut: {sum(cut_counts[label].values())} {label} no longer placed: "
                + ", ".join(f"{n} x{c}" for n, c in sorted(cut_counts[label].items())))
    # a tag still placed somewhere keeps its data; an object in a palette or Forge's lists matching --cut that nothing
    # places is cut too (Forge's own props)
    listed = {handle & 0xFFFF for entries, rows in kinds.values() for at, handle in entries if handle != 0xFFFFFFFF}
    for k in range(len(SANDBOX_LISTS)):
        b = m.block(s + SANDBOX + 12 * k, PALETTE_ENTRY)
        listed |= {m.u32(b.offset(i) + 12) & 0xFFFF for i in range(b.count) if m.u32(b.offset(i) + 12) != 0xFFFFFFFF}
    for tag in listed:
        name = m.tag_names.get(tag, "")
        if name and _match(name, patterns) and not _match(name, keep):
            cut_tags.add(tag)
    cut_tags = {t for t in cut_tags if not left.get(t)} | gone

    # Forge's lists: the cut tags' entries go, the repointed ones name the target (duplicates dropped)
    for k, label in enumerate(SANDBOX_LISTS):
        b = m.block(s + SANDBOX + 12 * k, PALETTE_ENTRY)
        if not b.count:
            continue
        kept_entries, removed, seen = [], [], set()
        for i in range(b.count):
            raw = bytearray(m.tags[b.offset(i): b.offset(i) + PALETTE_ENTRY])
            handle = struct.unpack_from(">I", raw, 12)[0]
            tag = handle & 0xFFFF
            name = name_of(handle)
            target = repoint_target(tag, name)
            if handle != 0xFFFFFFFF and target != tag:
                struct.pack_into(">I", raw, 12, _handle(m, target))
                tag = target
            if handle != 0xFFFFFFFF and (tag in cut_tags or tag in seen):
                removed.append(name.split(chr(92))[-1])
                continue
            seen.add(tag)
            kept_entries.append(bytes(raw))
        if removed or any(kept_entries[i] != bytes(m.tags[b.offset(i): b.offset(i) + PALETTE_ENTRY])
                          for i in range(len(kept_entries))):
            data = b"".join(kept_entries) + bytes(PALETTE_ENTRY * (b.count - len(kept_entries)))
            patches.append((b.offset(0), data))
            patches.append((s + SANDBOX + 12 * k, struct.pack(">i", len(kept_entries))))
            if removed:
                log(f"--cut: Forge's {label} list loses {len(removed)} of {b.count}: {', '.join(removed)}")

    if not cut_tags:
        log("--cut: nothing cut")
        return set(), patches
    # the tags only the cut ones lead to
    edges = h3x_textures.tag_references(m)
    for tag, group in m.tag_groups.items():
        if group in ("zone", "play"):
            edges.pop(tag, None)
    referenced = {target for targets in edges.values() for target in targets}
    roots = [tag for tag, group in m.tag_groups.items()
             if (tag not in referenced or tag == scenario) and tag not in cut_tags and group not in ("zone", "play")]

    def reach(starts, skip_from=frozenset(), skip=frozenset()):
        seen, stack = set(), list(starts)
        while stack:
            tag = stack.pop()
            if tag in seen:
                continue
            seen.add(tag)
            for target in edges.get(tag, ()):
                if not (tag in skip_from and target in skip):
                    stack.append(target)
        return seen
    # (the scenario's references to the cut tags are left out of the walk; with --cut-forge-only also the multiplayer
    # globals' to every tag its patterns name -- the vehicles and the equipment's deployed objects, which no palette
    # holds -- and the kept models' variant objects naming them: the Warthog's Gauss turret is a variant of the
    # Warthog itself)
    skip = set(cut_tags)
    skip_from_mulg = {tag for tag, name in m.tag_names.items() if forge_only and _match(name, forge_only)}
    skip_edges, forge_patches = _forge_only_references(m, skip_from_mulg, edges, log) if forge_only else (set(), [])
    patches += forge_patches

    def reach_cut(starts):
        seen, stack = set(), list(starts)
        while stack:
            tag = stack.pop()
            if tag in seen:
                continue
            seen.add(tag)
            # (an AI character names every vehicle it may ride; no AI runs in a multiplayer game: Isolation's flood pods
            # lead to one through their explosion)
            from_mulg = m.tag_groups.get(tag) in ("mulg", "char")
            for target in edges.get(tag, ()):
                if tag == scenario and target in skip:
                    continue
                if from_mulg and target in skip_from_mulg:
                    continue
                if (tag, target) in skip_edges:
                    continue
                stack.append(target)
        return seen
    others = reach_cut(roots)
    only = reach(set(cut_tags) | skip_from_mulg) - others
    log(f"--cut: {len(cut_tags)} object tags cut ({', '.join(sorted(m.tag_names.get(t, '?').split(chr(92))[-1] for t in cut_tags))}); "
        f"{len(only)} tags are theirs alone")
    return only, patches


def _handle(m, tag):
    """the full handle (salt and index) of a tag, from the tags header's instance table"""
    o = m.at(m.tags_header_va, 0x28)
    count, instances = struct.unpack_from(">iI", m.tags, o + 8)
    io = m.at(instances, count * 8)
    salt = struct.unpack_from(">H", m.tags, io + tag * 8 + 2)[0]
    return (salt << 16) | tag


def _references_at(m, tag, tables):
    """(buffer offset, target handle, struct name) of every tag reference inside a tag: h3refs.Walker's walk of the
    swap tables' layouts, keeping where each reference is"""
    import h3refs
    ops, structs, names, groups = tables
    t = m.tags
    out = []

    def at(va, size):
        o = va - m.base
        return None if va == 0 or o < 0 or o + size > len(t) else o

    def walk(si, off, seen):
        cur = off
        size, first, count = structs[si]
        for kind, cnt, arg in ops[first:first + count]:
            if kind == h3refs.REF:
                for k in range(cnt):
                    index = struct.unpack_from(">I", t, cur + 16 * k + 12)[0]
                    if index != 0xFFFFFFFF:
                        out.append((cur + 16 * k, index, names[si]))
                cur += 16 * cnt
            elif kind == h3refs.BLOCK:
                bcount, baddr = struct.unpack_from(">iI", t, cur)
                esize = structs[arg][0]
                if bcount > 0 and baddr and esize:
                    bo = at(baddr, bcount * esize)
                    if bo is not None and (bo, arg) not in seen:
                        seen.add((bo, arg))
                        for k in range(bcount):
                            walk(arg, bo + k * esize, seen)
                cur += 12
            elif kind == h3refs.INLINE:
                esize = structs[arg][0]
                for k in range(cnt):
                    walk(arg, cur + k * esize, seen)
                cur += esize * cnt
            elif kind in (h3refs.INTEROP, h3refs.POINTER):
                va = struct.unpack_from(">I", t, cur)[0]
                if va:
                    o = at(va, structs[arg][0])
                    if o is not None and (o, arg) not in seen:
                        seen.add((o, arg))
                        walk(arg, o, seen)
                cur += h3refs.WIDTH[kind]
            else:
                cur += h3refs.WIDTH[kind] * cnt
    root = groups.get(m.tag_groups.get(tag))
    if root is not None:
        off = at(m.tag_addresses[tag], structs[root][0])
        if off is not None:
            walk(root, off, set())
    return out


NONE_REFERENCE = struct.pack(">I", 0xFFFFFFFF)


def _forge_only_references(m, forge_tags, edges, log):
    """--cut-forge-only's references outside the scenario: (the (tag, target) edges the walk leaves out, the patches).
      - a kept model's variant objects (hlmt: Model.Variant.Object, a child object attached at a marker) naming a
        Forge-only tag name none: the Warthog's Gauss turret is its "gauss" variant's object, which only the Gauss
        Warthog (Forge's) uses; a Warthog made with that variant comes without a turret;
      - the multiplayer globals' vehicle selections (Model.GameVariantVehicle: what a game type's vehicle set swaps
        placed vehicles for, game_engine_remap_vehicle_definition_index) naming a Forge-only vehicle name none, so a
        vehicle set that would bring one places nothing there (object_placement.cpp: definition -1, no object) instead
        of a vehicle without data.
    A reference becomes none by its handle (-1; the group stays), as a retail map's selections of the vehicles it does
    not hold are. A model whose other fields name the same tag keeps it."""
    import os
    import h3refs
    tables = h3refs.load_tables(os.path.join(os.environ.get("H3X_PORT_DATA") or os.path.normpath(os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..", "data")), "cache_swap_tables.inc"))
    handles = {_handle(m, tag): tag for tag in forge_tags}
    skip_edges, patches, variants, selections = set(), [], [], []
    for tag, group in m.tag_groups.items():
        if group not in ("hlmt", "mulg") or tag in forge_tags:
            continue
        if not any(target in forge_tags for target in edges.get(tag, ())):
            continue
        refs = _references_at(m, tag, tables)
        wanted = ".Model.Variant.Object" if group == "hlmt" else ".GameVariantVehicle"
        by_target = defaultdict(list)
        for offset, handle, struct_name in refs:
            if handle in handles:
                by_target[handles[handle]].append((offset, ("." + struct_name).endswith(wanted)))
        for target, places in by_target.items():
            if group == "hlmt" and not all(ok for _, ok in places):
                continue
            for offset, ok in places:
                if ok:
                    patches.append((offset + 12, NONE_REFERENCE))
                    (variants if group == "hlmt" else selections).append(
                        f"{m.tag_names.get(tag, '?').split(chr(92))[-1]} -> {m.tag_names.get(target, '?').split(chr(92))[-1]}")
            if group == "hlmt":
                skip_edges.add((tag, target))
    if variants:
        log(f"--cut-forge-only: {len(variants)} model variant objects name none: {', '.join(sorted(variants))}")
    if selections:
        log(f"--cut-forge-only: {len(selections)} vehicle selections of the multiplayer globals name none (a vehicle "
            f"set that would bring one places nothing): {', '.join(sorted(selections))}")
    return skip_edges, patches
