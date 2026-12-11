#!/usr/bin/env python3
"""A player character whose data --drop took out of a map is shown as the one that stays (h3x_resources.py
--drop-alias, H3X_RESOURCES.md "A dropped player character is shown as one that stays").

A map converted with --drop 'objects\\characters\\elite\\*' has the Elite's tags but no render model, no animations
and no textures for it. The game picks what it shows for a player from the player's own choice of species, in three
places, all tag data:

  - globals ('matg' +0x164), player_representations (0x54 an element; 2 is the multiplayer Spartan, 3 the
    multiplayer Elite, 0 and 1 the campaign's, 4 the campaign's other Elites, 5 the Forge monitor): the first-person
    arms and body (render models) and the unit the HOST makes for the player, with its variant
    (game_get_player_character_type, player_find_player_character_unit_and_variant_info,
    first_person_weapons.cpp's attachment);
  - every weapon ('weap' +0x41c), first_person_interfaces (0x20 an element: a render model and an animation graph):
    element 0 is the Spartan's, 1 the Elite's (weapon_definition_get_first_person_interface_by_character);
  - the unit itself (an object: its model reference at +0x34), when ANOTHER machine hosts and makes the Elite's
    biped: the console is told its tag index.

So, for each player representation that leads to a render model or an animation graph without data:

  1. the representation becomes a copy of one that is whole (3 takes 2, the others 0, else whichever is whole):
     arms, body, unit and variant. The console as host then makes the Spartan's biped for such a player, and every
     machine in the game sees a Spartan;
  2. the unit it named draws and moves as the other's: its model reference (render model, collision model, animation
     graph and physics model together: they share one list of nodes) becomes the other unit's. Everything else in
     the biped's tag (its physics shape, speeds, camera, seats) stays. This is what a console that JOINED a game sees
     of an Elite the host made;
  3. every weapon whose Elite interface is without data and whose Spartan interface is whole gets the Spartan's in
     both elements.

Nothing is touched in a map where every representation is whole (a 128 MB map that keeps the Elite).

check() is what h3x_verify.py asks of ANY converted map: no player representation, no unit a retail representation
names and no weapon's second first-person interface is left leading to a model or graph without data.
"""

import os
import struct

NONE = 0xFFFFFFFF
REPRESENTATIONS = 0x164     # in the globals: the block of s_player_representation
OVERRIDES = 0x764           # in the scenario: override_player_representations, the same elements
REPRESENTATION = 0x54
SHOWN = 0x34                # a representation's arms, body, unit and variant (the two zoom sounds after them stay)
FIRST_PERSON = 0x20         # its arms and body
MODEL = 0x34                # an object definition's model reference
INTERFACES = 0x41C          # a weapon's first_person_interfaces
INTERFACE = 0x20
OBJECTS = {"bipd", "vehi", "gint", "weap", "eqip", "scen", "mach", "ctrl", "crat", "proj", "bloc", "crea", "term",
           "ssce", "efsc", "armr"}
PARTS = ("first-person arms", "first-person body", "unit")


class AliasError(Exception):
    pass


def _at(m, va, size):
    o = va - m.base
    if va == 0 or o < 0 or o + size > len(m.tags):
        raise AliasError(f"address {va:08x} (+{size:#x}) is outside the tag section")
    return o


def _u32(m, o):
    return struct.unpack_from(">I", m.tags, o)[0]


def _block(m, field, size):
    """(count, offset of element 0) of the tag block whose count and address are at `field`."""
    count, address = struct.unpack_from(">iI", m.tags, field)
    if count <= 0:
        return 0, 0
    return count, _at(m, address, count * size)


def reference(m, o):
    """The tag a tag reference at `o` names (its index), or None."""
    handle = _u32(m, o + 12)
    return None if handle == NONE else handle & 0xFFFF


def name(m, tag):
    if tag is None:
        return "nothing"
    return f"{getattr(m, 'tag_names', {}).get(tag, f'tag {tag}')}.{m.tag_groups.get(tag, '?')}"


def graph_references(m):
    """Which animation graphs each animation graph names (its parent, mostly): h3refs.py's walker, as
    h3x_textures.tag_references(), over the 'jmad' tags alone."""
    import h3refs
    tables = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data", "cache_swap_tables.inc"))
    ops, structs, names, groups = h3refs.load_tables(tables)
    root = groups.get("jmad")
    if root is None:
        return {}

    class View:   # what the walker needs of a map
        pass
    view = View()
    view.t = bytes(m.tags)
    view.base = m.base

    def at(va, size):
        o = va - m.base
        return None if va == 0 or o < 0 or o + size > len(view.t) else o
    view.at = at
    o = _at(m, m.tags_header_va, 0x28)
    count, instances = struct.unpack_from(">iI", m.tags, o + 8)
    io = _at(m, instances, count * 8)
    salts = [(i, struct.unpack_from(">H", m.tags, io + i * 8 + 2)[0]) for i in range(count)]
    walker = h3refs.Walker(view, ops, structs, names, groups, salts)
    edges = {}
    for index, group in m.tag_groups.items():
        if group != "jmad":
            continue
        off = at(m.tag_addresses[index], structs[root][0])
        if off is None:
            continue
        out = set()
        walker.walk(root, off, lambda top, target, element, sub, out=out: out.add(target))
        edges[index] = {t for t in out if t != index and m.tag_groups.get(t) == "jmad"}
    return edges


def lost_function(m, gone, graphs):
    """lost(tag): whether a tag leads to a render model or an animation graph of `gone` (the tags whose data the
    conversion dropped): such a model or graph itself, a graph whose parent is one, a model ('hlmt') whose render
    model or graph is one, an object whose model is one."""
    memo = {}

    def lost(tag):
        if tag is None or tag not in m.tag_groups:
            return False
        if tag in memo:
            return memo[tag]
        memo[tag] = False      # (a ring of references is not lost by itself)
        group = m.tag_groups[tag]
        result = False
        if group == "mode":
            result = tag in gone
        elif group == "jmad":
            result = tag in gone or any(lost(parent) for parent in graphs.get(tag, ()))
        elif group == "hlmt":
            o = _at(m, m.tag_addresses[tag], 0x40)
            result = lost(reference(m, o)) or lost(reference(m, o + 0x20))
        elif group in OBJECTS:
            result = lost(reference(m, _at(m, m.tag_addresses[tag], MODEL + 0x10) + MODEL))
        memo[tag] = result
        return result
    return lost


def representation_blocks(m):
    """[(label, count, offset of element 0)]: the globals' player representations, then the scenario's overrides."""
    out = []
    for group, field, label in (("matg", REPRESENTATIONS, "globals"), ("scnr", OVERRIDES, "the scenario's overrides")):
        tag = next((t for t, g in sorted(m.tag_groups.items()) if g == group), None)
        if tag is None:
            out.append((label, 0, 0))
            continue
        count, first = _block(m, _at(m, m.tag_addresses[tag], field + 12) + field, REPRESENTATION)
        out.append((label, count, first))
    return out


def _parts(m, o):
    return [reference(m, o), reference(m, o + 0x10), reference(m, o + 0x20)]


def _weapons(m):
    """[(weapon tag, offset of interface 0, offset of interface 1)] of the weapons with two first-person interfaces."""
    out = []
    for tag, group in sorted(m.tag_groups.items()):
        if group != "weap":
            continue
        count, first = _block(m, _at(m, m.tag_addresses[tag], INTERFACES + 12) + INTERFACES, INTERFACE)
        if count >= 2:
            out.append((tag, first, first + INTERFACE))
    return out


def plan(m, gone, mode, log):
    """The patches [(tag section offset, bytes)] that show every player representation without data as one that is
    whole. mode: "spartan" (all of it), "view" (a test: the representation keeps its unit, so that this console, as
    host, still makes the Elite's biped and one sees what a console that joined another host's game would), "none"."""
    if mode == "none" or not gone:
        return []
    lost = lost_function(m, gone, graph_references(m))
    blocks = representation_blocks(m)
    _, main_count, main_first = blocks[0]
    whole = [i for i in range(main_count)
             if reference(m, main_first + i * REPRESENTATION + 0x20) is not None
             and not any(lost(t) for t in _parts(m, main_first + i * REPRESENTATION))]
    patches = []
    shown = 0
    for label, count, first in blocks:
        for i in range(count):
            o = first + i * REPRESENTATION
            if not any(lost(t) for t in _parts(m, o)):
                continue
            order = (2, 0) if i in (2, 3, 5) else (0, 2)
            source = next((j for j in order if j in whole), whole[0] if whole else None)
            if source is None:
                log(f"--drop-alias: {label}, player representation {i} ({name(m, reference(m, o + 0x20))}) is without "
                    "data and no other representation is whole: left as it is")
                continue
            s = main_first + source * REPRESENTATION
            patches.append((o, bytes(m.tags[s:s + (SHOWN if mode == "spartan" else FIRST_PERSON)])))
            shown += 1
            unit, other = reference(m, o + 0x20), reference(m, s + 0x20)
            text = (f"--drop-alias {mode}: {label}, player representation {i} ({name(m, unit)}) is without data: "
                    f"it becomes representation {source} ({name(m, other)})"
                    + ("" if mode == "spartan" else " for the first person only (its unit stays: a test)"))
            if unit is not None and other is not None and unit != other and lost(unit) \
                    and m.tag_groups.get(unit) in OBJECTS and m.tag_groups.get(other) in OBJECTS:
                a = _at(m, m.tag_addresses[unit], MODEL + 0x10) + MODEL
                b = _at(m, m.tag_addresses[other], MODEL + 0x10) + MODEL
                patches.append((a, bytes(m.tags[b:b + 0x10])))
                text += f"; {name(m, unit)} draws and moves as {name(m, reference(m, b))}"
            log(text)
    if not shown:
        return []
    weapons = []
    for tag, a, b in _weapons(m):
        lost_a = lost(reference(m, a)) or lost(reference(m, a + 0x10))
        lost_b = lost(reference(m, b)) or lost(reference(m, b + 0x10))
        if lost_b and not lost_a:
            patches.append((b, bytes(m.tags[a:a + INTERFACE])))
            weapons.append(getattr(m, "tag_names", {}).get(tag, f"tag {tag}").split("\\")[-1])
    log(f"--drop-alias {mode}: {len(weapons)} weapons' second first-person interface (the Elite's) was without data "
        "and is now their first (the Spartan's)" + (": " + ", ".join(weapons) if weapons else ""))
    return patches


def allowed(old, new):
    """Where the converted map's tags may differ from the retail map's because of plan(): [(offset, length)], each
    only if the new bytes are those of the retail element they were copied from."""
    out = []
    old_blocks, new_blocks = representation_blocks(old), representation_blocks(new)
    _, main_count, main_first = old_blocks[0]
    sources = [bytes(old.tags[main_first + j * REPRESENTATION:main_first + j * REPRESENTATION + SHOWN]) for j in range(main_count)]
    units = set()
    for (_, count, first), (_, new_count, new_first) in zip(old_blocks, new_blocks):
        if (count, first) != (new_count, new_first):
            continue
        for i in range(count):
            o = first + i * REPRESENTATION
            was, now = bytes(old.tags[o:o + SHOWN]), bytes(new.tags[o:o + SHOWN])
            unit = reference(old, o + 0x20)
            if unit is not None and old.tag_groups.get(unit) in OBJECTS:
                units.add(unit)
            if now != was and any(now == s or (now[:FIRST_PERSON] == s[:FIRST_PERSON] and now[FIRST_PERSON:] == was[FIRST_PERSON:])
                                  for s in sources):
                out.append((o, SHOWN))
    models = {}
    for unit in units:
        a = _at(old, old.tag_addresses[unit], MODEL + 0x10) + MODEL
        models[unit] = (a, bytes(old.tags[a:a + 0x10]))
    for unit, (a, was) in models.items():
        now = bytes(new.tags[a:a + 0x10])
        if now != was and any(now == other for u, (_, other) in models.items() if u != unit):
            out.append((a, 0x10))
    for tag, a, b in _weapons(old):
        if bytes(new.tags[b:b + INTERFACE]) != bytes(old.tags[b:b + INTERFACE]) \
                and bytes(new.tags[b:b + INTERFACE]) == bytes(old.tags[a:a + INTERFACE]):
            out.append((b, INTERFACE))
    return out


def check(old, new, gone):
    """What is wrong with the converted map's player characters: a list of sentences, empty when nothing is."""
    lost = lost_function(new, gone, graph_references(new) if gone else {})
    problems = []
    for (label, count, first), (_, old_count, old_first) in zip(representation_blocks(new), representation_blocks(old)):
        for i in range(count):
            for what, tag in zip(PARTS, _parts(new, first + i * REPRESENTATION)):
                if lost(tag):
                    problems.append(f"{label}, player representation {i}: its {what} {name(new, tag)} leads to a model or "
                                    "an animation graph without data")
        for i in range(old_count):
            unit = reference(old, old_first + i * REPRESENTATION + 0x20)
            if unit is not None and lost(unit):
                problems.append(f"{name(new, unit)}, the unit of the retail map's player representation {i} (another "
                                "host may still make it): its model has no data")
    for tag, a, b in _weapons(new):
        lost_a = lost(reference(new, a)) or lost(reference(new, a + 0x10))
        lost_b = lost(reference(new, b)) or lost(reference(new, b + 0x10))
        if lost_b and not lost_a:
            problems.append(f"{name(new, tag)}: its second first-person interface (the Elite's) has no data and its "
                            "first has")
    return sorted(set(problems))
