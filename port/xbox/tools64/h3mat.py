#!/usr/bin/env python3
"""The materials of a Halo 3 map: each one's shader template and its textures by parameter name.

    h3mat.py <file.map> [tag ...]          the materials named (tag indices or datum handles, in hex: e1e60070 or 70)
    h3mat.py <file.map> --names            every texture parameter name, with how many materials have it
    h3mat.py <file.map> --diffuse          what the game's "diffuse map" query names in each kind of material

A material is a tag of group 'rm  ' or one of its kinds (rmsh, rmtr, rmhg, rmfl, rmd , rmw , ...). Its
"postprocess" block (s_render_method_postprocess_definition, include/render_methods/render_method_definitions.h)
names a template ('rmt2') and holds the textures; the template holds the parameters' names as string ids, the
textures' in its block at 0x6c, in the same order as the material's textures. The console's renderer draws one
texture a surface (port/xbox/render): this tool is how its choice of that texture is checked against the maps.

Layouts: the tag header and instances as h3tags.py; a material's postprocess block at 0x28 of its tag; the header's
string id table at 0x158 (count, buffer size, index offset, buffer offset: debug section addresses).
"""

import os
import struct
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h3tags  # noqa: E402

MATERIAL_GROUPS = ("rm  ", "rmsh", "rmtr", "rmhg", "rmfl", "rmd ", "rmw ", "rmct", "rmcs", "rmbk", "rmss", "rmzo",
                   "rmgl", "rmsk", "rmp ", "rmb ", "rmlv", "rmc ")
QUERY_NAMES = ("diffuse_weights", "diffuse_map", "diffuse_map_green", "diffuse_map_blue", "diffuse_color",
               "diffuse_map_alpha")


class Materials:
    def __init__(self, path):
        import isofile
        f, size = isofile.open_path(path)      # a map inside a disc image is read in place
        self.map = h3tags.Map(f, 0, size)
        self.t = self.map.t
        self.tags = {tag[0]: tag for tag in self.map.tags()}
        self.by_address = {tag[3]: tag for tag in self.tags.values()}
        h = self.map.h
        count, size, index_offset, buffer_offset = struct.unpack_from(">iiII", h, 0x158)
        delta = self.map.sec_addr[0]
        f.seek(index_offset + delta)
        offsets = struct.unpack(f">{count}i", f.read(4 * count))
        f.seek(buffer_offset + delta)
        buffer = f.read(size)
        self.strings = []
        for o in offsets:
            self.strings.append(buffer[o:buffer.index(b"\0", o)].decode("latin-1") if 0 <= o < len(buffer) else "")

    def string(self, value):
        """A string id's text. The game's ids are an index (16 bits), a set (8) and a length (8); the strings of
        the fixed sets come first in the table, set by set (the offsets are this build's), and an index of set 0
        past them is the table's own."""
        index, group = value & 0xFFFF, (value >> 16) & 0xFF
        # set 0, found from this build's maps: base_map is id 0x5dd and string 0xd37, detail_map 0x656 and 0xdb0
        # (the other sets' strings fill the table before it; their offsets are not worked out here)
        if group == 0 and 1 <= index <= 0x685:
            at = index + 0x75A
        elif group == 0:
            at = index
        else:
            at = -1
        return self.strings[at] if 0 <= at < len(self.strings) else f"?{value:08x}"

    def block(self, offset):
        count, address = struct.unpack_from(">iI", self.t, offset)
        return count, (self.map.at(address, 1) if count > 0 else None)

    def reference(self, offset):
        group = self.t[offset:offset + 4].decode("latin-1")
        handle = struct.unpack_from(">I", self.t, offset + 12)[0]
        tag = self.tags.get(handle & 0xFFFF) if handle != 0xFFFFFFFF else None
        return group, handle, tag

    def template_texture_names(self, template_tag):
        o = self.map.at(template_tag[3], 0x78)
        count, at = self.block(o + 0x6C)
        return [self.string(struct.unpack_from(">I", self.t, at + 4 * i)[0]) for i in range(count)] if at is not None else []

    def material(self, tag):
        """dict: template, blend, flags, query (six shorts), textures [(name, bitmap tag, bitmap index, formats)]"""
        o = self.map.at(tag[3], 0x34)
        count, at = self.block(o + 0x28)
        if at is None:
            return None
        _, _, template = self.reference(at)
        names = self.template_texture_names(template) if template else []
        texture_count, textures_at = self.block(at + 0x10)
        blend, flags = struct.unpack_from(">ii", self.t, at + 0x68)
        query = struct.unpack_from(">6h", self.t, at + 0x74)
        textures = []
        for i in range(texture_count if textures_at is not None else 0):
            e = textures_at + i * 0x18
            _, _, bitmap = self.reference(e)
            bitmap_index = struct.unpack_from(">H", self.t, e + 0x10)[0]
            formats = ""
            if bitmap:
                rows = self.map.bitmaps(bitmap)
                formats = ", ".join(f"{r['format']} {r['width']}x{r['height']}" for r in rows[:3]) + (" ..." if len(rows) > 3 else "")
            textures.append((names[i] if i < len(names) else f"#{i}", bitmap[2] if bitmap else "(none)", bitmap_index, formats))
        return dict(template=template[2] if template else "(none)", blend=blend, flags=flags, query=query, textures=textures)

    def materials(self):
        for tag in self.tags.values():
            if tag[1] in MATERIAL_GROUPS or tag[1].startswith("rm"):
                if tag[1] in ("rmt2", "rmdf", "rmop"):
                    continue
                m = self.material(tag)
                if m:
                    yield tag, m


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    mats = Materials(sys.argv[1])
    arguments = sys.argv[2:]
    if arguments == ["--names"]:
        names = Counter()
        for tag, m in mats.materials():
            for name, _, _, _ in m["textures"]:
                names[(tag[1], name)] += 1
        for (group, name), n in sorted(names.items(), key=lambda e: (e[0][0], -e[1])):
            print(f"{group} {name:<40} {n}")
        return
    if arguments == ["--diffuse"]:
        seen = defaultdict(Counter)
        formats = defaultdict(Counter)
        for tag, m in mats.materials():
            q = m["query"][1]
            name = m["textures"][q][0] if 0 <= q < len(m["textures"]) else "(none)"
            seen[tag[1]][name] += 1
            if 0 <= q < len(m["textures"]):
                formats[tag[1]][m["textures"][q][3].split(" ")[0]] += 1
        for group in sorted(seen):
            print(group, dict(seen[group].most_common(8)), "formats", dict(formats[group].most_common(6)))
        return
    for text in arguments:
        index = int(text, 16) & 0xFFFF
        tag = mats.tags.get(index)
        if not tag:
            print(f"{text}: no such tag")
            continue
        m = mats.material(tag)
        print(f"{text}: '{tag[1]}' {tag[2]}")
        if not m:
            print("   not a material (no postprocess block)")
            continue
        print(f"   template {m['template']}")
        print(f"   blend {m['blend']}, flags {m['flags']:#x}, query " +
              ", ".join(f"{n}={v}" for n, v in zip(QUERY_NAMES, m["query"]) if v != -1))
        for i, (name, bitmap, bitmap_index, formats) in enumerate(m["textures"]):
            print(f"   {i:2} {name:<28} {bitmap}[{bitmap_index}]  {formats}")


if __name__ == "__main__":
    main()
