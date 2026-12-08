#!/usr/bin/env python3
# The required textures of a map: their sizes as authored, as resident (a texture whose top level is on an optional
# page is resident from level 1), and as the console's renderer draws them (largest side capped).
import os
import struct
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from h3tags import Map  # noqa: E402
from h3res import Resources, MANIFEST_BLOCKS  # noqa: E402

path = sys.argv[1]
cap = int(sys.argv[2]) if len(sys.argv) > 2 else 256
with open(path, "rb") as f:
    m = Map(f, 0, os.path.getsize(path))
    r = Resources(m)
count = r.resources[0]
required = set()
for offset, label in MANIFEST_BLOCKS:
    if label == "zone sets, zones only":
        for man in r.manifests(offset):
            required |= man["required"]
required = {i for i in required if i < count}
everything = {i: r.resource(i) for i in required}
tex = {i: e for i, e in everything.items() if e["group"] == "bitm"}
print(len(tex), "required texture resources")

by_owner = defaultdict(list)
for i, e in tex.items():
    by_owner[e["owner"] & 0xFFFF].append(i)

images = []
unmatched = 0
for tag_index, indices in by_owner.items():
    tag = r.by_index.get(tag_index)
    if not tag:
        continue
    rows = m.bitmaps(tag)
    o = m.at(tag[3], 0xA4)
    refs = []
    for block_at in (0x8C, 0x98):
        n, addr = struct.unpack_from(">iI", m.t, o + block_at)
        if n > 0:
            ro = m.at(addr, n * 8)
            if ro is not None:
                refs.append([struct.unpack_from(">I", m.t, ro + k * 8)[0] & 0xFFFF for k in range(n)])
            else:
                refs.append([])
        else:
            refs.append([])
    plain, interleaved = refs
    for k, row in enumerate(rows):
        res = plain[k] if k < len(plain) else None
        if res is None or res not in tex:
            # an interleaved pair shares one resource
            res = next((x for x in interleaved if x in tex), None) if not plain else res
        if res is None or res not in tex:
            unmatched += 1
            continue
        e = tex[res]
        images.append((tag[2], row, e))
print(len(images), "images matched to them;", unmatched, "images of those tags belong to no required resource")


def side_bucket(n):
    for limit in (2048, 1024, 512, 256, 128, 64):
        if n >= limit:
            return f">= {limit}" if limit == 2048 else str(limit)
    return "under 64"


authored = Counter()
resident = Counter()
drawn = Counter()
formats = Counter()
optional = 0
cut_by_cap = 0
ui = Counter()
other = Counter()
biggest = []
for name, row, e in images:
    w, h = row["width"], row["height"]
    largest = max(w, h)
    authored[side_bucket(largest)] += 1
    formats[row["format"]] += 1
    res_side = largest
    if e["secondary"] > 0 and row["mips"] > 1:
        optional += 1
        res_side = max(1, largest // 2)
    resident[side_bucket(res_side)] += 1
    drawn_side = res_side
    while drawn_side > cap:
        drawn_side //= 2
    if drawn_side < res_side:
        cut_by_cap += 1
    drawn[side_bucket(drawn_side)] += 1
    is_ui = name.replace("\\", "/").lower().startswith("ui/")
    (ui if is_ui else other)[f"{w}x{h}"] += 1
    biggest.append((w * h, f"{w}x{h}", row["format"], row["mips"], name))

order = [">= 2048", "1024", "512", "256", "128", "64", "under 64"]
print(f"\nlargest side   authored   resident   drawn (cap {cap})")
for key in order:
    print(f"  {key:>9}   {authored[key]:8d}   {resident[key]:8d}   {drawn[key]:8d}")
print(f"\n{optional} have their top level on an optional page (resident from the next level down)")
print(f"{cut_by_cap} are larger than {cap} as resident and are drawn smaller")
print("\nformats:", ", ".join(f"{k} {v}" for k, v in formats.most_common()))
print("\nmenu screen art, most common sizes:", ", ".join(f"{k} ({v})" for k, v in ui.most_common(10)))
print("3D object and scene textures, most common sizes:", ", ".join(f"{k} ({v})" for k, v in other.most_common(10)))
print("\nthe largest as authored:")
for area, size, fmt, mips, name in sorted(biggest, reverse=True)[:14]:
    print(f"  {size:>10} {fmt:<10} {mips} levels  {name}")

# what the same textures would take at lower caps, in their own formats (h3tags' figures: all levels)
mb = lambda n: f"{n / 1048576:6.2f} MB"
totals = Counter()
unsupported = Counter()
for name, row, e in images:
    totals["authored"] += row["native"]
    for c in (512, 256, 128, 64):
        totals[c] += row[f"cap{c}"]
    if row["format"] in ("dxn", "ctx1", "dxn_mono_alpha", "abgrfp16", "dxt5a_mono", "dxt5a_alpha", "dxt3a_mono", "dxt3a_alpha"):
        unsupported[row["format"]] += 1
print("\nall levels, own formats: authored", mb(totals["authored"]), "| capped at 512:", mb(totals[512]), "| 256:", mb(totals[256]),
      "| 128:", mb(totals[128]), "| 64:", mb(totals[64]))
print("formats the console's renderer has no reader for yet:", dict(unsupported))
