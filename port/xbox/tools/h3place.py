#!/usr/bin/env python3
"""Debug: a scenario's placement blocks and palettes (counts, element sizes, palette indices)."""
import os
import struct
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import iso_get  # noqa: E402
from h3tags import Map  # noqa: E402
from h3refs import load_tables, scenario_fields, BLOCK, INLINE, WIDTH  # noqa: E402

iso, map_name, tables_path, scen_header = sys.argv[1:5]
ops, structs, names, groups = load_tables(tables_path)
fields, _ = scenario_fields(scen_header)
with open(iso, "rb") as f:
    _, files = iso_get.entries(f)
    hit = [e for e in files if e[0].lower() == f"maps/{map_name}.map"][0]
    m = Map(f, hit[1], hit[2])
    tags = m.tags()
by_index = {t[0]: t for t in tags}
scnr = next(t for t in tags if t[1] == "scnr")
soff = m.at(scnr[3], structs[groups["scnr"]][0])
size, first, count = structs[groups["scnr"]]
elem_at, cur = {}, 0
for kind, cnt, arg in ops[first:first + count]:
    if kind == BLOCK:
        elem_at[cur] = arg
    cur += structs[arg][0] * cnt if kind == INLINE else WIDTH.get(kind, 0) * cnt
at = {name: off for off, (name, typ, cnt) in fields.items()}
for inst, pal in (("weapons", "weapon_palette"), ("vehicles", "vehicle_palette"), ("equipment", "equipment_palette"),
                  ("crates", "crate_palette"), ("scenery", "scenery_palette")):
    io_, po = at[inst], at[pal]
    elem = elem_at.get(io_)
    icount, iaddr = struct.unpack_from(">iI", m.t, soff + io_)
    pcount, paddr = struct.unpack_from(">iI", m.t, soff + po)
    esize = structs[elem][0]
    print(f"== {inst}: {icount} placements, element {names[elem]} {esize:#x}; {pal}: {pcount} entries "
          f"(palette element {names[elem_at.get(po)]} {structs[elem_at.get(po)][0]:#x})")
    ib = m.at(iaddr, icount * esize)
    idx = Counter(struct.unpack_from(">h", m.t, ib + k * esize)[0] for k in range(icount))
    pb = m.at(paddr, pcount * 0x30)
    for k in range(pcount):
        group, index = struct.unpack_from(">4sxxxxxxxxI", m.t, pb + k * 0x30)
        ti = index & 0xFFFF
        name = by_index.get(ti, [0, "?", "?"])[2] if index != 0xFFFFFFFF else "(none)"
        print(f"   [{k:2d}] {idx.get(k, 0):3d}x {group.decode('latin-1')} {name}")
    bad = {k: v for k, v in idx.items() if not 0 <= k < pcount}
    if bad:
        print("   out-of-range palette indices:", bad)
