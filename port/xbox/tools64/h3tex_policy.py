#!/usr/bin/env python3
"""Sorts a map's textures by role and area and estimates their size under a cut policy
for the 64 MB original Xbox (reads <map>_bitmaps.csv from h3tags.py).

    h3tex_policy.py <csv dir> <map> [<map> ...]

Roles come from the tag name and format, areas from the tag path. The policy is a first
proposal at Halo CE-like sizes; each rule is a line in POLICY below. NV2A formats: DXT1/3/5,
A8, L8 (y8), AL8 (ay8), A8L8, R5G6B5, A1R5G5B5, A4R4G4B4, (X|A)8R8G8B8. Halo 3's DXN, CTX1
and DXT3A/DXT5A families have no NV2A equivalent and are converted (or dropped with the
effect that needs them)."""

import csv
import os
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from h3tags import image_bytes, capped, FORMATS  # noqa: E402

FORMAT_ID = {v[0]: k for k, v in FORMATS.items()}
# Halo 3 format -> what the NV2A gets
CONVERT = {
    "dxn_mono_alpha": "dxt5", "dxt5a_mono": "dxt1", "dxt3a_mono": "dxt1",
    "dxt5a_alpha": "dxt5", "dxt3a_alpha": "dxt3", "dxt5a": "dxt5", "dxt3a": "dxt3", "dxt3a_1111": "dxt3",
    "abgrfp16": "a8r8g8b8", "abgrfp32": "a8r8g8b8", "a16b16g16r16": "a8r8g8b8", "a2r10g10b10": "a8r8g8b8",
    "dxn": "dxt1", "ctx1": "dxt1", "v8u8": "v8u8", "q8w8v8u8": "a8r8g8b8", "v16u16": "v8u8",
}


def role_of(name, fmt, btype):
    n = name.lower()
    if "lightmap" in n:
        return "lightmap"
    if btype == "cube":
        return "cubemap"
    if fmt in ("dxn", "ctx1", "v8u8") or any(k in n for k in ("bump", "normal", "_nm", "zbump", "_norm")):
        return "normal"
    if "spec" in n:
        return "specular"
    if "detail" in n:
        return "detail"
    if "illum" in n:
        return "self-illum"
    return "color"


def area_of(name):
    n = name.lower()
    if n.startswith("ui\\"):
        return "ui"
    if n.startswith("levels\\ui\\mainmenu"):
        return "menu scene"
    if "\\decals\\" in n or n.startswith("decals"):
        return "decals"
    if n.startswith("fx\\") or "\\effects\\" in n or "\\particles\\" in n or n.startswith("effects\\"):
        return "effects"
    if "\\sky\\" in n or n.startswith("levels\\multi\\riverworld\\sky"):
        return "sky"
    if n.startswith("levels\\multi\\riverworld") or n.startswith("levels\\multi\\"):
        return "level"
    if n.startswith("levels\\shared"):
        return "level shared"
    for k, v in (("objects\\characters", "characters"), ("objects\\vehicles", "vehicles"),
                 ("objects\\weapons", "weapons"), ("objects\\", "objects")):
        if n.startswith(k):
            return v
    return "other"


def policy(role, area):
    """(action, cap): drop, cap the largest side, or replace."""
    if role in ("normal", "specular"):
        return ("drop", 0)          # no per-pixel lighting or specular on the NV2A path
    if role == "lightmap":
        return ("replace", 512)     # one baked colour lightmap page instead of the SH array
    if role == "cubemap":
        return ("cap", 32)          # tiny reflection cubes, as Halo CE's
    if role in ("detail", "self-illum"):
        return ("cap", 128)
    if area == "ui":
        return ("ui", 256)          # drawn at 640x480, not 1152x640: half size, at most 256
    if area in ("effects", "decals"):
        return ("cap", 128)
    return ("cap", 256)             # world, sky, characters, vehicles, weapons


OPAQUE_AREAS = ("level", "level shared", "characters", "vehicles", "weapons", "objects", "menu scene", "sky")


def is_water(name):
    n = name.lower()
    return "rasterizer\\water\\" in n or "\\water\\water_ripples" in n or "_displ_water" in n


def cut_bytes(r, action, cap, stage_b=False):
    """stage_b: also DXT1 for opaque colour maps (their alpha was Halo 3's specular mask)
    and no textures for the full water shader (simple water uses its colour map only)."""
    w, h, d, mips = int(r["width"]), int(r["height"]), int(r["depth"]), int(r["mips"])
    faces = 6 if r["type"] == "cube" else 1
    fmt = CONVERT.get(r["format"], r["format"])
    if stage_b:
        if is_water(r["tag"]):
            return 0, fmt
        if r.get("role") == "color" and r.get("area") in OPAQUE_AREAS and fmt in ("dxt5", "dxt3"):
            fmt = "dxt1"
    fid = FORMAT_ID[fmt]
    if action == "drop":
        return 0, fmt
    if action == "replace":
        cw, ch, cd, cl = capped(w, h, 1, 12, cap)
        return image_bytes(cw, ch, 1, FORMAT_ID["dxt1"], 12, 1), "dxt1"
    if action == "ui":
        if max(w, h) > 64:
            w, h, mips = max(1, w // 2), max(1, h // 2), max(1, mips - 1)
    cw, ch, cd, cl = capped(w, h, d, mips, cap)
    return image_bytes(cw, ch, cd, fid, cl, faces), fmt


def mb(n):
    return f"{n / 2 ** 20:7.2f} MB"


def main():
    src = sys.argv[1]
    for map_name in sys.argv[2:]:
        rows = list(csv.DictReader(open(os.path.join(src, f"{map_name}_bitmaps.csv"))))
        by_role = defaultdict(lambda: [0, 0, 0])
        by_area = defaultdict(lambda: [0, 0, 0])
        out = []
        for r in rows:
            role = role_of(r["tag"], r["format"], r["type"])
            area = area_of(r["tag"])
            action, cap = policy(role, area)
            after, fmt = cut_bytes(r, action, cap)
            after_b, fmt_b = cut_bytes(dict(r, role=role, area=area), action, cap, stage_b=True)
            native = int(r["native"])
            for table, key in ((by_role, role), (by_area, area)):
                table[key][0] += 1
                table[key][1] += native
                table[key][2] += after
                table[key].append(after_b) if len(table[key]) == 3 else table[key].__setitem__(3, table[key][3] + after_b)
            out.append(dict(r, role=role, area=area, action=f"{action} {cap}" if cap else action,
                            xbox_format=fmt, xbox_bytes=after, b_format=fmt_b, b_bytes=after_b))
        with open(os.path.join(src, f"{map_name}_policy.csv"), "w", newline="") as o:
            w = csv.DictWriter(o, fieldnames=list(out[0].keys()))
            w.writeheader()
            for r in sorted(out, key=lambda r: -r["xbox_bytes"]):
                w.writerow(r)
        nat = sum(v[1] for v in by_role.values())
        aft = sum(v[2] for v in by_role.values())
        aft_b = sum(v[3] for v in by_role.values())
        print(f"== {map_name}: {len(rows)} images, {mb(nat)} native -> {mb(aft)} under the policy "
              f"({100 * aft / nat:.1f}%) -> {mb(aft_b)} with DXT1 opaque colour + no water textures")
        print(f"   {'role':12} {'images':>6} {'native':>11} {'policy':>11} {'+ stage B':>11}")
        for k, (c, n, a, b) in sorted(by_role.items(), key=lambda kv: -kv[1][1]):
            print(f"   {k:12} {c:6d} {mb(n)} {mb(a)} {mb(b)}")
        print(f"   {'area':12} {'images':>6} {'native':>11} {'policy':>11} {'+ stage B':>11}")
        for k, (c, n, a, b) in sorted(by_area.items(), key=lambda kv: -kv[1][1]):
            print(f"   {k:12} {c:6d} {mb(n)} {mb(a)} {mb(b)}")
        print("   largest after the cut:")
        for r in sorted(out, key=lambda r: -r["xbox_bytes"])[:15]:
            print(f"   {r['xbox_bytes'] / 1024:7.0f} KB  {r['width']:>4}x{r['height']:<4} {r['format']:>14} -> "
                  f"{r['xbox_format']:8} {r['action']:12} {r['area']:12} {r['tag']}")
        print()


if __name__ == "__main__":
    main()
