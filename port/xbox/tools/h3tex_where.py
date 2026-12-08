#!/usr/bin/env python3
"""What is left after the texture policy: water textures, and the stage-B total by folder.

    h3tex_where.py <csv dir> <map> [depth]"""
import csv
import os
import sys
from collections import defaultdict

src, name = sys.argv[1], sys.argv[2]
depth = int(sys.argv[3]) if len(sys.argv) > 3 else 3
rows = list(csv.DictReader(open(os.path.join(src, f"{name}_policy.csv"))))
kb = lambda n: f"{n / 1024:8.0f} KB"

print("== water-related textures (name contains 'water'):")
w_nat = w_a = w_b = 0
for r in sorted(rows, key=lambda r: -int(r["native"])):
    if "water" in r["tag"].lower():
        w_nat += int(r["native"]); w_a += int(r["xbox_bytes"]); w_b += int(r["b_bytes"])
        print(f"  {kb(int(r['native']))} native {kb(int(r['xbox_bytes']))} policy {kb(int(r['b_bytes']))} stage B  "
              f"{r['width']}x{r['height']} {r['type']} {r['format']} {r['role']}  {r['tag']}")
print(f"  total {kb(w_nat)} native, {kb(w_a)} policy, {kb(w_b)} stage B")

print(f"\n== stage-B bytes by folder (first {depth} levels):")
folders = defaultdict(lambda: [0, 0])
for r in rows:
    key = "\\".join(r["tag"].split("\\")[:depth])
    folders[key][0] += 1
    folders[key][1] += int(r["b_bytes"])
total = sum(v[1] for v in folders.values())
run = 0
for k, (c, b) in sorted(folders.items(), key=lambda kv: -kv[1][1])[:45]:
    run += b
    print(f"  {kb(b)} {100 * b / total:5.1f}% (cum {100 * run / total:5.1f}%) {c:4d} images  {k}")
print(f"  total {total / 2**20:.2f} MB")
