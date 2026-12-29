#!/usr/bin/env python3
"""h3x_groundplan.py <retail.map> <out.json>: a first recipe for h3x_ground.py, worked out from a level's own materials.

The multiplayer maps' recipes (build 107) were written by hand; a campaign level has up to eighteen blended grounds, and they
follow the same few patterns (build 108):

  a layer's tile     its detail map, if it repeats, else its base map; the relief is its bump maps at the nearest whole number
                     of repeats, or the tile's own brightness where the level gives none. What lies once over the ground
                     (an "overlay") and what repeats slowly goes into the colour picture, which the tool does by itself.
  the grain          the layer with the largest share of the ground: it is drawn in the first pass. The others, up to three,
                     are the second pass's layers.
  the sizes          the colours half as large as the blend map, 512 at most; the weights half of that.

Layers with less than one hundredth of the ground are left out. The result is written one material a line, to be read and
changed by hand.
"""

import json
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.environ.get("H3X_TOOLS") or os.path.dirname(os.path.abspath(__file__)))
import h3x_ground  # noqa: E402
import h3x_hash  # noqa: E402
import h3x_resources as res  # noqa: E402
import h3x_terrain  # noqa: E402
import h3x_textures  # noqa: E402
from h3x_map import MapFile  # noqa: E402

REPEATS = 3.0       # a map that lies at least this many times over the ground is a tile's
LEAST = 0.01


def main():
    m = MapFile(sys.argv[1])
    near = os.path.dirname(os.path.abspath(sys.argv[1]))
    retail = res.Retail(m, res.Sources(m, near, h3x_hash.find_salt(near=(near,))))
    parts, _ = res.collect_parts(m)
    textures = h3x_textures.collect(m)
    names_of = h3x_terrain.template_names(m)
    by_tag = {}
    for t in textures:
        by_tag.setdefault(t.tag, {})[t.image] = t
    by_segment = {(p.segment, p.tier): p for p in parts}
    tiles, materials = {}, {}
    users, chosen = h3x_ground._users(m), {}

    def picture(t):
        low = by_segment.get((t.record["segment"], 1))
        return h3x_ground.Picture(t, (retail.part(by_segment[(t.record["segment"], 0)]), retail.part(low) if low else None))

    for tag, group in sorted(m.tag_groups.items(), key=lambda e: m.tag_names.get(e[0], "")):
        if group != "rmtr":
            continue
        post = m.block(m.at(m.tag_addresses[tag], 0x34) + 0x28, 0x84)
        if not post.count:
            continue
        short = m.tag_names.get(tag, "?").split("\\")[-1]
        entries, constants = m.block(post.at + 0x10, 0x18), m.block(post.at + 0x1C, 0x10)
        query = struct.unpack_from(">6h", m.tags, post.at + 0x74)
        names = names_of.get(m.u32(post.at + 12) & 0xFFFF, [])

        def entry(i):
            """(texture, name, u, v) or None for the default pictures"""
            e = entries.offset(i)
            t = by_tag.get(m.u32(e + 12) & 0xFFFF, {}).get(struct.unpack_from(">H", m.tags, e + 0x10)[0])
            if t is None or max(t.width, t.height) <= 4 or t.type != 0 or t.pair_index is not None \
                    or (t.record["segment"], 0) not in by_segment:
                return None
            constant = m.tags[e + 0x15]
            s = struct.unpack_from(">4f", m.tags, constants.offset(constant)) if constant < constants.count else (1.0, 1.0)
            return t, t.tag_name.split("\\")[-1], abs(s[0]), abs(s[1])
        blend = entry(query[0])
        if blend is None:
            print(f"{short}: no blend map: left out")
            continue
        raw = np.maximum(picture(blend[0]).sample(128, 128, 1, 1), 0).astype(np.float64)
        raw[..., :3] = raw[..., :3] ** (1 / 2.2)
        slots, layers = (query[1], query[2], query[3], query[5]), {}
        for c in range(4):
            i = slots[c]
            if 0 <= i < entries.count and i + 1 < len(names) and names[i].startswith("base_map") and names[i + 1].startswith("detail_map"):
                layers[c] = (entry(i), entry(i + 1), [b for b in (entry(k) for k in (i + 2, i + 3) if k < len(names) and "bump" in names[k]) if b])
            else:
                raw[..., c] = 0
        shares = (raw / np.maximum(raw.sum(-1, keepdims=True), 1e-4)).mean((0, 1))
        fellows = users.get(post.at, set()) | users.get(entries.at, set()) | users.get(constants.at, set())
        like = next((chosen[f] for f in fellows if f in chosen), None)      # (materials that share blocks are made alike)
        uses, relief = {}, {}
        for c, (base, detail, bumps) in layers.items():
            if shares[c] < (LEAST if len(fellows) < 2 else 0):
                continue
            many = lambda q: q is not None and max(q[2], q[3]) >= REPEATS        # noqa: E731
            top = detail if many(detail) else base if many(base) else None
            if top is None:
                continue
            _, name, u, v = top
            bump = []
            for b, strength in zip(bumps, (1.0, 0.7)):
                times = min(b[2] / max(u, 1e-3), b[3] / max(v, 1e-3))
                if times >= 0.4 and len(bump) < 2:
                    bump.append([b[1], int(min(8, max(1, round(times)))), strength])
                elif max(b[2], b[3]) >= 1.0 and max(b[2], b[3]) <= 40:
                    relief.setdefault(str(c), []).append([b[1], round(b[2], 3), round(b[3], 3), 0.8])
            if not bump:
                bump = [["luma", 1, 1.0]]
            key = next((k for k, d in tiles.items() if d["maps"][0][0] == name and (d["relief"] == bump or bump[0][0] == "luma")), None)
            if key is None:
                key = name
                while key in tiles:
                    key += "_"
                size = max(top[0].width, top[0].height)
                tiles[key] = {"side": 512 if size >= 512 else 256, "repeat": [round(u, 3), round(v, 3)], "maps": [[name, 1]],
                              "relief": bump, "flatten": 0.5}
            uses[c] = [key, round(u, 3), round(v, 3)]
        if not uses:
            print(f"{short}: nothing in it repeats: left out")
            continue
        if like:
            grain, rest = like
            under = [c for c, v in uses.items() if str(c) not in rest]
        else:
            main_layer = max(uses, key=lambda c: shares[c])
            grain = uses.pop(main_layer)
            under = [main_layer] + [c for c, v in uses.items() if v == grain]
            rest = {str(c): v for c, v in uses.items() if v != grain}
        chosen[tag] = (grain, rest)
        t = blend[0]
        half = lambda n: int(min(512, max(128, 2 ** round(np.log2(n / 2)))))     # noqa: E731
        size = [half(t.width), half(t.height)]
        d = {"colour": size, "weights": [max(64, n // 2) for n in size], "grain": grain, "under": sorted(under), "layers": rest}
        if relief:
            d["relief"] = relief
        materials[short] = d
        print(f"{short}: shares " + " ".join(f"{'RGBA'[c]} {shares[c] * 100:.0f}%" for c in layers))
    with open(sys.argv[2], "w", newline="\n") as out:
        line = lambda table: ",\n".join(f"  {json.dumps(k)}: {json.dumps(v)}" for k, v in table.items())     # noqa: E731
        out.write('{"tiles": {\n' + line(tiles) + '\n },\n "materials": {\n' + line(materials) + "\n }}\n")
    print(f"{len(materials)} materials, {len(tiles)} tiles")


if __name__ == "__main__":
    main()
