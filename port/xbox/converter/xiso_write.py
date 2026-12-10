#!/usr/bin/env python3
"""Writes an original-Xbox disc image (XDVDFS, "XISO") straight from files, without a staging folder.

The layout is extract-xiso's (nxdk tools/extract-xiso, `extract-xiso -c`): 64 KB of zeros, the volume descriptor
at 0x10000 ("MICROSOFT*XBOX*MEDIA", the root table's sector and size, a FILETIME, the magic again at its end), the
root directory table at sector 0x108, then the other tables and the files, each on a sector of its own, padded
with 0xFF, and the image padded to 64 KB. A directory table is a binary tree of entries (left and right offsets
in 4-byte units, first sector, size, attributes, name) whose root is its first entry: the console walks it from
there comparing names with a-z folded to A-Z. Entries are 4-byte aligned and none crosses a sector boundary.

    xiso_write.py <folder> <out.iso>      (a folder's files as a disc, for tests)
"""

import os
import struct
import sys
import time

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
HEADER_OFFSET = 0x10000
ROOT_SECTOR = 0x108
ATTR_DIR = 0x10
ATTR_ARCHIVE = 0x20
PAD = 0xFF


class XisoError(Exception):
    pass


def name_key(name):
    """The order the console compares names in (extract-xiso avl_compare_key): bytes with a-z folded to A-Z."""
    return name.encode("latin-1").upper()


def sectors(size):
    return (size + SECTOR - 1) // SECTOR


class Node:
    def __init__(self, name, directory=False, size=0, source=None):
        self.name = name
        self.directory = directory
        self.size = size              # a file's size, or a directory table's size in bytes (unrounded)
        self.source = source          # a file's contents: a path, or a callable giving a readable file object
        self.children = {}            # name_key -> Node
        self.sector = 0
        self.table = b""


def build_tree(files):
    """files: (disc path with '/', size, source). The root Node."""
    root = Node("", directory=True)
    for path, size, source in files:
        parts = [p for p in path.replace("\\", "/").split("/") if p]
        if not parts:
            raise XisoError(f"an empty disc path: {path!r}")
        node = root
        for part in parts[:-1]:
            key = name_key(part)
            child = node.children.get(key)
            if child is None:
                child = node.children[key] = Node(part, directory=True)
            elif not child.directory:
                raise XisoError(f"{path}: {part} is a file and a folder")
            node = child
        key = name_key(parts[-1])
        if key in node.children:
            raise XisoError(f"{path} is on the disc twice")
        if len(parts[-1].encode("latin-1")) > 255:
            raise XisoError(f"{path}: the name is longer than 255 characters")
        if size >= 1 << 32:
            raise XisoError(f"{path}: {size} bytes is more than a disc file can hold")
        node.children[key] = Node(parts[-1], size=size, source=source)
    return root


def _layout_table(directory):
    """The directory's entries as a balanced tree in prefix order (root first, as the console starts there):
    [(node, offset, left_node, right_node)], and the table's size."""
    ordered = [directory.children[k] for k in sorted(directory.children)]
    entries = []
    offsets = {}
    size = 0

    def place(lo, hi):
        nonlocal size
        if lo >= hi:
            return None
        mid = (lo + hi) // 2
        node = ordered[mid]
        length = 14 + len(node.name.encode("latin-1"))
        length += (4 - length % 4) % 4
        if sectors(size + length) > sectors(size):   # an entry may not cross into the next sector
            size += (SECTOR - size % SECTOR) % SECTOR
        offsets[id(node)] = size
        record = [node, size, None, None]
        entries.append(record)
        size += length
        record[2] = place(lo, mid)
        record[3] = place(mid + 1, hi)
        return node

    place(0, len(ordered))
    return entries, offsets, size


def plan(root):
    """Gives every table and file its sector; the image's size in sectors."""
    directories = []

    def walk(node):
        directories.append(node)
        for key in sorted(node.children):
            child = node.children[key]
            if child.directory:
                walk(child)

    walk(root)
    layouts = {}
    for d in directories:
        entries, offsets, size = _layout_table(d)
        if not entries:
            size = SECTOR   # (extract-xiso gives an empty folder one sector of padding)
        layouts[id(d)] = (entries, offsets)
        d.size = size
    sector = ROOT_SECTOR
    for d in directories:
        d.sector = sector
        sector += max(1, sectors(d.size))
    files = []
    for d in directories:
        for key in sorted(d.children):
            child = d.children[key]
            if not child.directory:
                child.sector = sector
                sector += sectors(child.size)
                files.append(child)
    for d in directories:
        entries, offsets = layouts[id(d)]
        table = bytearray([PAD]) * (max(1, sectors(d.size)) * SECTOR)
        for node, offset, left, right in entries:
            if node.directory:
                size = max(1, sectors(node.size)) * SECTOR   # a folder's entry gives its table's size in whole sectors
            else:
                size = node.size
            name = node.name.encode("latin-1")
            struct.pack_into("<HHIIBB", table, offset,
                             offsets[id(left)] // 4 if left is not None else 0,
                             offsets[id(right)] // 4 if right is not None else 0,
                             node.sector, size, ATTR_DIR if node.directory else ATTR_ARCHIVE, len(name))
            table[offset + 14:offset + 14 + len(name)] = name
        d.table = bytes(table)
    return files, sector


def _filetime_now():
    return int((time.time() + 11644473600) * 10_000_000)


def write_xiso(out_path, files, progress=None, cancelled=None):
    """files: (disc path, size, source); source is a path or a callable returning a file object at the data's
    start. progress(bytes_written, bytes_total) is called as the files go in; cancelled() stops the writing."""
    root = build_tree(files)
    order, total_sectors = plan(root)
    total_sectors += (-total_sectors) % (0x10000 // SECTOR)
    total = total_sectors * SECTOR
    directories = []

    def gather(node):
        directories.append(node)
        for key in sorted(node.children):
            if node.children[key].directory:
                gather(node.children[key])

    gather(root)
    done = 0
    buffer = 8 << 20
    with open(out_path, "wb") as out:
        out.write(bytes(HEADER_OFFSET))
        header = bytearray(SECTOR)
        header[0:20] = MAGIC
        struct.pack_into("<IIQ", header, 20, root.sector, root.size, _filetime_now())
        header[SECTOR - 20:SECTOR] = MAGIC
        out.write(header)
        out.write(bytes([PAD]) * (ROOT_SECTOR * SECTOR - out.tell()))
        for d in directories:
            if out.tell() != d.sector * SECTOR:
                raise XisoError("directory tables out of place")
            out.write(d.table)
        for node in order:
            if out.tell() != node.sector * SECTOR:
                raise XisoError(f"{node.name}: out of place")
            src = open(node.source, "rb") if isinstance(node.source, (str, os.PathLike)) else node.source()
            try:
                left = node.size
                while left:
                    if cancelled and cancelled():
                        raise XisoError("cancelled")
                    chunk = src.read(min(left, buffer))
                    if not chunk:
                        raise XisoError(f"{node.name}: the source ended {left} bytes early")
                    out.write(chunk)
                    left -= len(chunk)
                    done += len(chunk)
                    if progress:
                        progress(done, total)
            finally:
                src.close()
            pad = (-node.size) % SECTOR
            if pad:
                out.write(bytes([PAD]) * pad)
        out.write(bytes(total - out.tell()))
    return total


def folder_files(folder):
    out = []
    for base, dirs, names in os.walk(folder):
        dirs.sort()
        for name in sorted(names):
            path = os.path.join(base, name)
            rel = os.path.relpath(path, folder).replace(os.sep, "/")
            out.append((rel, os.path.getsize(path), path))
    return out


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    size = write_xiso(sys.argv[2], folder_files(sys.argv[1]))
    print(f"{size / 2**20:.1f} MB: {sys.argv[2]}")


if __name__ == "__main__":
    main()
