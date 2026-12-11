#!/usr/bin/env python3
"""Finer cuts for a map that must fit a 64 MB console: animation groups no mode of the map can play, and render
models that keep one permutation a region. h3x_resources.py calls `animation_drops` (--drop-animations) and
h3x_geometry.py calls `permutation_plan` (--one-permutation). Both read only the tags.

Animation graphs ('jmad', include/animations/animation_definition_types.h; layouts from
port/data/cache_swap_tables.inc, struct 407 and below):

  graph (0x104): +0x50 animations (0x88: +0x00 name, +0x24 parent and +0x26 next animation index, +0x28 resource
      group, +0x2a its member), +0x5c modes (0x28: +0x00 name, +0x04 weapon classes), +0x74 object overlays (0x14: +0x04 animation id),
      +0xf8 resource groups (0xc: member count, the resource's handle)
  weapon class (0x1c): +0x00 name, +0x04 weapon types (0x34: +0x00 name, then the animation set inline at +0x04)
  animation set (0x30): +0x00 actions and +0x0c overlays (0x8: name, animation id), +0x18 death and damage
      (0x10: name, directions (0xc: regions (0x4: animation id))), +0x24 transitions (0x18: +0x0c destinations
      (0x14: +0x10 animation id))
  animation id: graph index (-1: this graph), animation index

The game reaches an animation's data only when it plays it (get_animation_data); it finds what to play through the
modes (mode, weapon class, weapon type, action), the overlays and the chain of next animations (an animation's parent
is followed too, to be safe). A resource group is left without data only when every animation of it that anything
names is named under a mode/class label that --drop-animations lists; a group nothing names keeps its data.

Render models ('mode', struct 539): +0x0c regions (0x10: +0x00 name, +0x04 permutations (0x10: +0x00 name, +0x04
mesh index, +0x06 mesh count)), +0x20 instance placements, +0x64 the render geometry (s_render_geometry, 0x84:
+0x04 meshes, 0x4c each). --one-permutation points every permutation of a region at the meshes of the region's
"base" permutation (the first when none is called so); the meshes nothing then names are never drawn, and the
vertex and index buffers only they use lose their bytes (h3x_geometry.py, as the PRT streams do). Every Spartan
then wears the default armour; the armour a profile chooses is not shown."""

import fnmatch
import struct
from collections import defaultdict

from h3x_map import MapError

GRAPH_ANIMATIONS, GRAPH_MODES, GRAPH_OVERLAYS, GRAPH_GROUPS = 0x50, 0x5C, 0x74, 0xF8
MODEL_REGIONS, MODEL_INSTANCES, MODEL_GEOMETRY = 0x0C, 0x20, 0x64
MESH = 0x4C


class Strings:
    """String ids as text. Set 0's fixed strings (0 .. 0x4b6, 'betray') come first in the debug section's table,
    then the other sets' 0x75a strings, then the rest of set 0 (checked on Epitaph: 0x8a 'combat', 0x7ac
    'mongoose_d', 0x5dd and the materials' parameter names as h3x_policy.py finds them)."""

    FIXED, OTHER_SETS = 0x4B7, 0x75A

    def __init__(self, m):
        count, size, index_offset, buffer_offset = struct.unpack_from(">iiII", m.header, 0x158)
        m.f.seek(index_offset + m.deltas[0])
        offsets = struct.unpack(f">{count}i", m.f.read(4 * count))
        m.f.seek(buffer_offset + m.deltas[0])
        buffer = m.f.read(size)
        self.strings = []
        for o in offsets:
            end = buffer.find(b"\0", o) if 0 <= o < len(buffer) else -1
            self.strings.append(buffer[o:end].decode("latin-1") if end >= 0 else "")

    def __call__(self, value):
        index, group = value & 0xFFFF, (value >> 16) & 0xFF
        if value == 0:
            return ""
        if group != 0:
            return f"?{value:08x}"
        at = index if index < self.FIXED else index + self.OTHER_SETS
        return self.strings[at] if 0 <= at < len(self.strings) else f"?{value:08x}"


# ---- animation graphs ----

def parse_animation_specs(items):
    """--drop-animations 'GRAPH_GLOB=LABEL,LABEL...' -> [(graph glob, [label globs])]; a label is a mode or
    mode:class (fnmatch patterns: 'mongoose_*', '*:sword')."""
    out = []
    for item in items or []:
        graph, sep, labels = item.rpartition("=")
        if not sep or not graph or not labels:
            raise MapError(f"--drop-animations {item}: GRAPH_GLOB=LABEL[,LABEL...]")
        out.append((graph, [label.strip().lower() for label in labels.split(",") if label.strip()]))
    return out


def graph_labels(m, tag, strings):
    """For every resource group of the graph: the set of 'mode:class' labels its named animations are reached by
    (empty: nothing names an animation of it). Also the resource handle of each group."""
    g = m.at(m.tag_addresses[tag], 0x104)
    anims = m.block(g + GRAPH_ANIMATIONS, 0x88)
    animations = []
    for i in range(anims.count):
        o = anims.offset(i)
        parent, nxt, group = struct.unpack_from(">HHh", m.tags, o + 0x24)
        animations.append((group, nxt, parent))
    rg = m.block(g + GRAPH_GROUPS, 0xC)
    handles = [m.u32(rg.offset(i) + 4) for i in range(rg.count)]
    labels = defaultdict(set)

    def reach(label, graph_index, animation_index):
        """The animation, the chain of its next animations and their parent animations (whatever the game does with
        a parent, an animation that is reached keeps its parent's group too)."""
        if graph_index not in (-1, 0):
            return
        seen = set()
        todo = [animation_index]
        while todo:
            index = todo.pop()
            if not 0 <= index < len(animations) or index in seen:
                continue
            seen.add(index)
            group, nxt, parent = animations[index]
            labels[group].add(label)
            for other in (nxt, parent):
                if other != 0xFFFF:
                    todo.append(other)

    modes = m.block(g + GRAPH_MODES, 0x28)
    for i in range(modes.count):
        mo = modes.offset(i)
        mode = strings(m.u32(mo)).lower()
        classes = m.block(mo + 4, 0x1C)
        for c in range(classes.count):
            co = classes.offset(c)
            label = f"{mode}:{strings(m.u32(co)).lower()}"
            types = m.block(co + 4, 0x34)
            for t in range(types.count):
                to = types.offset(t)
                for field in (0x4, 0x10):
                    entries = m.block(to + field, 8)
                    for e in range(entries.count):
                        reach(label, *struct.unpack_from(">hh", m.tags, entries.offset(e) + 4))
                deaths = m.block(to + 0x1C, 0x10)
                for d in range(deaths.count):
                    directions = m.block(deaths.offset(d) + 4, 0xC)
                    for r in range(directions.count):
                        regions = m.block(directions.offset(r), 4)
                        for q in range(regions.count):
                            reach(label, *struct.unpack_from(">hh", m.tags, regions.offset(q)))
                transitions = m.block(to + 0x28, 0x18)
                for x in range(transitions.count):
                    destinations = m.block(transitions.offset(x) + 0xC, 0x14)
                    for y in range(destinations.count):
                        reach(label, *struct.unpack_from(">hh", m.tags, destinations.offset(y) + 0x10))
    overlays = m.block(g + GRAPH_OVERLAYS, 0x14)
    for i in range(overlays.count):
        reach("(overlay)", *struct.unpack_from(">hh", m.tags, overlays.offset(i) + 4))
    return handles, labels


def animation_drops(m, items, log):
    """The resources (indices) of animation groups that only dropped mode/class labels reach."""
    specs = parse_animation_specs(items)
    if not specs:
        return set()
    strings = Strings(m)
    out = set()
    for tag, group in sorted(m.tag_groups.items()):
        if group != "jmad":
            continue
        name = m.tag_names.get(tag, "")
        patterns = [labels for glob, labels in specs if fnmatch.fnmatchcase(name.lower(), glob.lower())]
        if not patterns:
            continue
        patterns = [p for labels in patterns for p in labels]
        handles, labels = graph_labels(m, tag, strings)

        def dropped(label):
            mode = label.split(":")[0]
            return any(fnmatch.fnmatchcase(label, p) or (":" not in p and fnmatch.fnmatchcase(mode, p)) for p in patterns)
        chosen, kept_shared, foreign = [], 0, 0
        for index, handle in enumerate(handles):
            reached = labels.get(index, set())
            if handle == 0xFFFFFFFF or not reached:
                continue
            resource = handle & 0xFFFF
            if resource >= m.resources.count or (m.resource(resource)["owner"] & 0xFFFF) != tag:
                # (a group whose resource another tag owns, as powerup_red's: left alone)
                foreign += 1
                continue
            if all(dropped(label) for label in reached):
                chosen.append((index, resource, sorted(reached)))
            elif any(dropped(label) for label in reached):
                kept_shared += 1
        out |= {resource for index, resource, reached in chosen}
        labels_dropped = sorted({label for index, resource, reached in chosen for label in reached})
        if chosen or kept_shared:
            log(f"--drop-animations {name}: {len(chosen)} of {len(handles)} resource groups ({', '.join(labels_dropped)}); "
                f"{kept_shared} groups that a dropped label reaches stay for the labels that keep them"
                + (f"; {foreign} groups whose resource another tag owns left alone" if foreign else ""))
    return out


# ---- dual wielding ----

WEAPON_FLAGS = 0x1AC                     # weapon_definition.flags (include/items/weapon_definitions.h, asserted)
DUAL_WIELD_BITS = (1 << 22) | (1 << 23)  # can be dual wielded, can only be dual wielded (weapon_definition_flags.h)


def no_dual_wield(m, log):
    """--no-dual-wield: no weapon can be dual wielded (weapon_can_be_dual_wielded tests only these two bits), so
    no unit ever holds a weapon in its left hand and the graphs' 'dual' weapon class is never played. Returns the
    tag patches."""
    patches, names = [], []
    for tag, group in sorted(m.tag_groups.items()):
        if group != "weap":
            continue
        at = m.at(m.tag_addresses[tag], WEAPON_FLAGS + 4) + WEAPON_FLAGS
        flags = m.u32(at)
        if flags & DUAL_WIELD_BITS:
            patches.append((at, struct.pack(">I", flags & ~DUAL_WIELD_BITS)))
            names.append(m.tag_names.get(tag, "?").split(chr(92))[-1])
    log(f"--no-dual-wield: {len(patches)} weapons can no longer be dual wielded ({', '.join(names) or 'none'})")
    return patches


# ---- render model permutations ----

def permutation_plan(m, geometries, globs, log=None):
    """{resource: set of ('vertex'|'index', buffer index) whose bytes go}, [(offset in the tags, bytes)] for the
    permutations, and lines to log. geometries: h3x_geometry.collect(m)."""
    if not globs:
        return {}, [], []
    strings = Strings(m)
    by_resource = {g.resource: g for g in geometries}
    empty, patches, lines = {}, [], []
    for tag, group in sorted(m.tag_groups.items()):
        name = m.tag_names.get(tag, "")
        if group != "mode" or not any(fnmatch.fnmatchcase(name.lower(), glob.lower()) for glob in globs):
            continue
        t = m.at(m.tag_addresses[tag], 0x1CC)
        if m.s32(t + MODEL_INSTANCES) > 0:
            lines.append(f"--one-permutation {name}: left as it is (it has instance placements)")
            continue
        geometry_at = t + MODEL_GEOMETRY
        handle = m.u32(geometry_at + 0x7C)
        g = by_resource.get(handle & 0xFFFF)
        if g is None or g.problem or geometry_at not in g.structures:
            lines.append(f"--one-permutation {name}: left as it is (its geometry resource is not one h3x_geometry reads)")
            continue
        if len(g.structures) != 1:
            lines.append(f"--one-permutation {name}: left as it is (another tag names its geometry resource too)")
            continue
        meshes = m.block(geometry_at + 4, MESH)
        regions = m.block(t + MODEL_REGIONS, 0x10)
        kept_meshes, all_named = set(), set()
        changed = 0
        for r in range(regions.count):
            perms = m.block(regions.offset(r) + 4, 0x10)
            if not perms.count:
                continue
            entries = [(strings(m.u32(perms.offset(p))), *struct.unpack_from(">hh", m.tags, perms.offset(p) + 4))
                       for p in range(perms.count)]
            default = next((p for p, e in enumerate(entries) if e[0] == "base"), 0)
            d_index, d_count = entries[default][1], entries[default][2]
            for p, (pname, index, count) in enumerate(entries):
                all_named.update(range(index, index + max(0, count)))
                if (index, count) != (d_index, d_count):
                    patches.append((perms.offset(p) + 4, struct.pack(">hh", d_index, d_count)))
                    changed += 1
            kept_meshes.update(range(d_index, d_index + max(0, d_count)))
        if not changed:
            continue
        users = defaultdict(set)     # (kind, buffer) -> meshes
        for k in range(meshes.count):
            o = meshes.offset(k)
            for b in struct.unpack_from(">8h", m.tags, o + 0x18):
                if b != -1:
                    users[("vertex", b)].add(k)
            for b in struct.unpack_from(">2h", m.tags, o + 0x28):
                if b != -1:
                    users[("index", b)].add(k)
        # a buffer some other user names (an instance's lightmap coordinates) is kept
        lightmapped = {b for b in g.vertex_buffers if any(use[0] == "instance lightmap coordinates" for use in b.uses)}
        gone = set()
        for key, mesh_set in users.items():
            if mesh_set & kept_meshes:
                continue
            if key[0] == "vertex" and g.vertex_buffers[key[1]] in lightmapped:
                continue
            gone.add(key)
        if gone:
            empty[g.resource] = gone
        sizes = sum((g.vertex_buffers if kind == "vertex" else g.index_buffers)[b].size for kind, b in gone)
        lines.append(f"--one-permutation {name}: {changed} permutations of {regions.count} regions point at their "
                     f"region's default; {meshes.count - len(kept_meshes)} of {meshes.count} meshes are named by none; "
                     f"{len(gone)} buffers, {sizes / 1024:.0f} KB of retail bytes, go")
    if log:
        for line in lines:
            log(line)
    return empty, patches, lines
