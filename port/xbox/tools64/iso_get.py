#!/usr/bin/env python3
"""Lists an Xbox / Xbox 360 disc image (XDVDFS) or copies single files out of it,
without extracting the whole disc.

    iso_get.py list <image.iso>
    iso_get.py get  <image.iso> <out_dir> <path in disc> [<path in disc> ...]

Paths use / and are matched without regard to case (maps/shared.map).
The game partition is found at the offsets port/tools/xiso knows: raw XISO,
XGD2 (Redump Halo 3), XGD3 and original-Xbox Redump images."""

import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
OFFSETS = (0x00000000, 0x0FD90000, 0x02080000, 0x18300000)
ATTR_DIR = 0x10


def partition(f):
    for base in OFFSETS:
        f.seek(base + 32 * SECTOR)
        head = f.read(28)
        if head[:20] == MAGIC:
            root_sector, root_size = struct.unpack_from("<II", head, 20)
            return base, root_sector, root_size
    sys.exit("not an Xbox disc image (no XDVDFS volume descriptor at the known offsets)")


def walk(f, base, sector, size, prefix, out):
    f.seek(base + sector * SECTOR)
    table = f.read(size)
    stack = [0]
    seen = set()
    while stack:
        off = stack.pop()
        if off in seen or off * 4 + 14 > len(table):
            continue
        seen.add(off)
        left, right, start, length, attr, name_len = struct.unpack_from("<HHIIBB", table, off * 4)
        if left == 0xFFFF:
            continue
        name = table[off * 4 + 14: off * 4 + 14 + name_len].decode("latin-1")
        path = prefix + name
        if attr & ATTR_DIR:
            if length:
                walk(f, base, start, length, path + "/", out)
        else:
            out.append((path, base + start * SECTOR, length))
        if left:
            stack.append(left)
        if right:
            stack.append(right)


def entries(f):
    base, root_sector, root_size = partition(f)
    out = []
    walk(f, base, root_sector, root_size, "", out)
    out.sort(key=lambda e: e[0].lower())
    return base, out


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("list", "get"):
        sys.exit(__doc__)
    with open(sys.argv[2], "rb") as f:
        base, files = entries(f)
        if sys.argv[1] == "list":
            print(f"# partition at 0x{base:X}, {len(files)} files, {sum(e[2] for e in files) / 2**20:.1f} MB")
            for path, _, length in files:
                print(f"{length:12d}  {path}")
            return
        if len(sys.argv) < 5:
            sys.exit(__doc__)
        out_dir = sys.argv[3]
        index = {path.lower(): (path, pos, length) for path, pos, length in files}
        for want in sys.argv[4:]:
            hit = index.get(want.replace("\\", "/").lower())
            if not hit:
                sys.exit(f"not on the disc: {want}")
            path, pos, length = hit
            dest = os.path.join(out_dir, *path.split("/"))
            os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
            f.seek(pos)
            with open(dest, "wb") as o:
                left = length
                while left:
                    chunk = f.read(min(left, 8 << 20))
                    if not chunk:
                        sys.exit(f"{path}: the image ends early")
                    o.write(chunk)
                    left -= len(chunk)
            print(f"{length:12d}  {dest}")


if __name__ == "__main__":
    main()
