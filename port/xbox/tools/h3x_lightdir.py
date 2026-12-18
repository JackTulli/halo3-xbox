#!/usr/bin/env python3
"""Stage 2L's directions (--lightmap-normals): the light Halo 3 baked is a linear spherical harmonic a lightmap texel
or a vertex (four coefficients a colour channel), and the Xbox 360's shaders take it along the surface's normal:

    E(n) = 0.282095 s0 + 0.325735 (-x s3 - y s1 + z s2)          (Halo's order; render_mesh.cpp, the object light)

The console's renderer has one plain colour a texel (h3x_lightmap.py bakes it), which was the constant term s0
alone: the light from all directions alike. Where the baked light comes from one side (Guardian: half the lit
texels have linear terms 1.44 times the constant term or more), a surface the light grazes (a tree's trunk under
light from above) came out as bright as one facing it, and the exposure, fitted to the mean, made the grazed ones
twice too bright. This module finds the surface normal at every lightmap texel and every per-vertex lighting vertex
from the retail geometry, so that h3x_lightmap.py can bake E(n) in s0's place, halved (along(): the exposure was
fitted on s0 alone, and a surface lit evenly over its half of the sky gets twice s0 along its normal):

    s0' = (s0 + 1.1547 (-x s3 - y s1 + z s2)) / 2, at least 0

What it reads (the Xbox 360's layouts, big-endian; include/structures/structure_bsp_tag.h and friends):
  sbsp (0x388): +0x00 import_info_checksum (= the lightmap data's structure_checksum, +4), +0xB4 clusters (0xDC:
      mesh_index +0x9C), +0x1B0 instanced_geometry_instances (0x78: real_matrix4x3 scale, forward, left, up,
      position; definition_index +0x34, lightmap_texcoords_index +0x38), +0x37C the
      collision resource's handle: its control data's root (s_structure_bsp_resources) has the instanced geometry
      definitions at +0xC (0xB8 each: mesh_index +0xB0)
  sLdT lightmap data (0x1B4): +0x100 static_per_vertex_lighting (0x10: sample_index +0xC), +0x10C
      cluster_static_per_vertex_lighting and +0x118 instanced_geometry_lighting (8 bytes: lightmap_index, primary,
      secondary), +0x130 render_geometry (0x84: meshes +4, per_instance_lightmap_texcoords +0x70 (0x10: sample_index
      s16 +0xC), resource handle +0x7C): the level's drawn geometry, its lightmap coordinates and its per-vertex
      lighting buffers (the BSP's own render_geometry, +0x2E0, names no resource)
  s_mesh (0x4C): +0 parts (0x10: index_start +4, index_count +6), +0x18 vertex buffers, +0x28 index buffers,
      +0x2E vertex type, +0x30 index buffer type (3 triangle list, 5 triangle strip)
  vertices: world (declaration 1, 32 bytes) normal at +20, rigid (2, 24 bytes) normal at +12, as DHenN3 (x: bits 0-9
      / 511, y: bits 10-20 / 1023, z: bits 21-31 / 1023, signed; geometry_sampling.cpp); lightmap coordinates two
      unsigned 16-bit numbers / 65535 (geometry_sampling_uncompress_lightmap_word)
Which light an instance has is as the renderer finds it (render_structure.cpp port_xbox_instance_light_set):
instanced_geometry_lighting[i].primary != -1: per vertex (that bucket's buffer), else .secondary != -1: one probe,
else per pixel through per_instance_lightmap_texcoords[lightmap_texcoords_index]. A cluster's mesh with a second
stream has the lightmap; cluster_static_per_vertex_lighting[c].primary names a per-vertex buffer for one without.

    h3x_lightdir.py <retail.map>      (a check: where the normals land against the lightmap's used texels)
"""

import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h3x_geometry  # noqa: E402
from h3x_map import MapError  # noqa: E402

FACTOR = 0.325735 / 0.282095


def dhenn3(word):
    x = word & 0x3FF
    y = (word >> 10) & 0x7FF
    z = (word >> 21) & 0x7FF
    if x & 0x200:
        x -= 0x400
    if y & 0x400:
        y -= 0x800
    if z & 0x400:
        z -= 0x800
    return x / 511.0, y / 1023.0, z / 1023.0


def unit(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length <= 1e-9:
        return None
    return v[0] / length, v[1] / length, v[2] / length


def decode_packed(word):
    """A per-vertex lighting word (file bytes e, b, g, r, signed; value = byte / 127 * 2^(e / 4)) -> (r, g, b)."""
    e = (word >> 24) - 256 if word >> 24 > 127 else word >> 24
    scale = 2.0 ** (e / 4.0) / 127.0
    out = []
    for shift in (0, 8, 16):
        byte = (word >> shift) & 0xFF
        out.append((byte - 256 if byte > 127 else byte) * scale)
    return out


class Directions:
    """The normals the bake needs, for every lightmap data block of the map:
    texels[(sLdT tag, lightmap index)] = (width, height, sums: {texel: [x, y, z, n]}) is filled by rasterize();
    vertices[(geometry resource, vertex buffer index)] = [the light along the vertex's normal, (r, g, b) as the
    packed constant term's units, or None where it has no normal: one a vertex], from the retail buffer's words 1
    to 4 (coefficients 0 to 3)."""

    def __init__(self):
        self.texels = {}
        self.vertices = {}
        self.notes = []


def _fixup_resolver(m, resource_index, info_at, info_size):
    """(control data offset in the tags, root offset, pointer(location, length) -> ('control'|'primary', offset))"""
    record = m.resource(resource_index)
    size = record["control_size"]
    if size <= 0 or record["control_offset"] < 0 or record["control_offset"] + size > info_size:
        raise MapError("no control data")
    control = info_at + record["control_offset"]
    root = record["root"] & 0x1FFFFFFF
    table = {}
    if record["fixup_count"] > 0:
        at = m.at(record["fixups"], record["fixup_count"] * 8)
        for k in range(record["fixup_count"]):
            location, value = struct.unpack_from(">II", m.tags, at + k * 8)
            table[location] = value

    def pointer(location):
        value = table.get(location)
        if value is None:
            return None
        kind = value >> 29
        return ("control" if kind == 1 else "primary" if kind == 2 else f"kind {kind}"), value & 0x1FFFFFFF

    return record, control, root, pointer


class _Resource:
    """A geometry resource's buffers and its retail primary part."""

    def __init__(self, g, data):
        self.g, self.data = g, data
        self.vertex = g.vertex_buffers
        self.index = g.index_buffers

    def words(self, b, at, count, stride):
        """The 32-bit big-endian word at `at` of each of the first `count` vertices."""
        base = b.offset + at
        data = self.data
        return [struct.unpack_from(">I", data, base + v * stride)[0] for v in range(count)]

    def texcoords(self, b):
        data = struct.unpack_from(f">{b.count * 2}H", self.data, b.offset)
        return [(data[2 * v] / 65535.0, data[2 * v + 1] / 65535.0) for v in range(b.count)]

    def triangles(self, m, mesh_at):
        """The mesh's triangles as vertex index triples (its parts' ranges of its first index buffer)."""
        index = m.s16(mesh_at + 0x28)
        kind = m.tags[mesh_at + 0x30]
        if index < 0 or index >= len(self.index):
            return []
        b = self.index[index]
        count = b.size // 2
        indices = struct.unpack_from(f">{count}H", self.data, b.offset)
        out = []
        parts = m.block(mesh_at, 0x10)
        ranges = [(m.u16(parts.offset(p) + 4), m.u16(parts.offset(p) + 6)) for p in range(parts.count)] or [(0, count)]
        for start, length in ranges:
            run = indices[start:start + length]
            if kind == 3:
                for i in range(0, len(run) - 2, 3):
                    a, b2, c = run[i], run[i + 1], run[i + 2]
                    if a != b2 and b2 != c and a != c:
                        out.append((a, b2, c))
            elif kind == 5:
                strip = []
                for v in list(run) + [0xFFFF]:
                    if v == 0xFFFF:
                        for i in range(len(strip) - 2):
                            a, b2, c = strip[i], strip[i + 1], strip[i + 2]
                            if a != b2 and b2 != c and a != c:
                                out.append((a, b2, c))
                        strip = []
                    else:
                        strip.append(v)
        return out


def _rasterize(sums, width, height, corners):
    """One triangle: corners = [(u, v, (x, y, z))] * 3. Adds the normal to every texel whose centre it covers (the
    centroid's texel when it covers none)."""
    (u0, v0, n0), (u1, v1, n1), (u2, v2, n2) = corners
    x0, y0, x1, y1, x2, y2 = u0 * width, v0 * height, u1 * width, v1 * height, u2 * width, v2 * height
    area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
    hit = False
    if abs(area) > 1e-12:
        lo_x = max(0, int(math.floor(min(x0, x1, x2) - 0.5)))
        hi_x = min(width - 1, int(math.ceil(max(x0, x1, x2) - 0.5)))
        lo_y = max(0, int(math.floor(min(y0, y1, y2) - 0.5)))
        hi_y = min(height - 1, int(math.ceil(max(y0, y1, y2) - 0.5)))
        inverse = 1.0 / area
        for ty in range(lo_y, hi_y + 1):
            cy = ty + 0.5
            for tx in range(lo_x, hi_x + 1):
                cx = tx + 0.5
                w0 = ((x1 - cx) * (y2 - cy) - (x2 - cx) * (y1 - cy)) * inverse
                w1 = ((x2 - cx) * (y0 - cy) - (x0 - cx) * (y2 - cy)) * inverse
                w2 = 1.0 - w0 - w1
                if w0 < -1e-6 or w1 < -1e-6 or w2 < -1e-6:
                    continue
                n = unit((w0 * n0[0] + w1 * n1[0] + w2 * n2[0], w0 * n0[1] + w1 * n1[1] + w2 * n2[1],
                          w0 * n0[2] + w1 * n1[2] + w2 * n2[2]))
                if n is None:
                    continue
                cell = sums.get(ty * width + tx)
                if cell is None:
                    sums[ty * width + tx] = [n[0], n[1], n[2], 1]
                else:
                    cell[0] += n[0]
                    cell[1] += n[1]
                    cell[2] += n[2]
                    cell[3] += 1
                hit = True
    if not hit:
        tx = min(width - 1, max(0, int((x0 + x1 + x2) / 3.0)))
        ty = min(height - 1, max(0, int((y0 + y1 + y2) / 3.0)))
        n = unit((n0[0] + n1[0] + n2[0], n0[1] + n1[1] + n2[1], n0[2] + n1[2] + n2[2]))
        if n is not None:
            cell = sums.setdefault(ty * width + tx, [0.0, 0.0, 0.0, 0])
            cell[0] += n[0]
            cell[1] += n[1]
            cell[2] += n[2]
            cell[3] += 1


def collect(m, retail, parts, sizes, log):
    """sizes: {(sLdT tag, lightmap index): (width, height)} of the coefficients images to find texels' normals for.
    Returns Directions."""
    out = Directions()
    by_segment = {(part.segment, part.tier): part for part in parts}
    geometries = {g.resource: g for g in h3x_geometry.collect(m) if not g.problem}
    info_at, info_size = h3x_geometry.fixup_information(m)
    resources = {}

    def resource(handle):
        index = handle & 0xFFFF
        if handle == 0xFFFFFFFF or index not in geometries:
            return None
        if index not in resources:
            g = geometries[index]
            part = by_segment.get((g.record["segment"], 0))
            resources[index] = _Resource(g, retail.part(part)) if part is not None else None
        return resources[index]

    bsps = {}
    for tag, group in m.tag_groups.items():
        if group == "sbsp":
            s = m.at(m.tag_addresses[tag], 0x388)
            bsps[m.u32(s)] = (tag, s)
    for tag, group in sorted(m.tag_groups.items()):
        if group != "sLdT":
            continue
        d = m.at(m.tag_addresses[tag], 0x58)
        lightmaps = m.block(d + 4, 0x1B4)
        for i in range(lightmaps.count):
            o = lightmaps.offset(i)
            found = bsps.get(m.u32(o + 4))
            if found is None:
                out.notes.append(f"lightmap {i}: no BSP with its checksum {m.u32(o + 4):08x}")
                continue
            bsp_tag, s = found
            # (the level's drawn geometry, clusters and instance meshes, lies in the lightmap data's own render
            # geometry, with the per-vertex lighting buffers and the instances' lightmap coordinates; the BSP's
            # render_geometry at +0x2E0 names no resource in the retail maps)
            geometry_at = o + 0x130
            level = light = resource(m.u32(geometry_at + 0x7C))
            if level is None:
                out.notes.append(f"lightmap {i}: the BSP's geometry resource is not readable")
                continue
            meshes = m.block(geometry_at + 4, 0x4C)
            size = sizes.get((tag, i))
            sums = {}
            width = height = 0
            if size:
                width, height = size
            counts = {"cluster texels": 0, "instance texels": 0, "cluster vertices": 0, "instance vertices": 0,
                      "probe": 0, "skipped": 0}

            def normals_of(mesh_index, rotation):
                """The unit normals of a mesh's vertices (world or rigid), turned by `rotation` (forward, left, up)."""
                mesh_at = meshes.offset(mesh_index)
                vb = m.s16(mesh_at + 0x18)
                vertex_type = m.tags[mesh_at + 0x2E]
                if vb < 0 or vb >= len(level.vertex):
                    return None, mesh_at
                b = level.vertex[vb]
                if vertex_type == 0 and b.stride == 32:
                    words = level.words(b, 20, b.count, 32)
                elif vertex_type == 1 and b.stride == 24:
                    words = level.words(b, 12, b.count, 24)
                else:
                    return None, mesh_at
                result = []
                for word in words:
                    n = dhenn3(word)
                    if rotation is not None:
                        f, l, u = rotation
                        n = (f[0] * n[0] + l[0] * n[1] + u[0] * n[2], f[1] * n[0] + l[1] * n[1] + u[1] * n[2],
                             f[2] * n[0] + l[2] * n[1] + u[2] * n[2])
                    result.append(unit(n))
                return result, mesh_at

            def lay(mesh_at, normals, coords, kind):
                if not size:
                    return
                for a, b2, c in level.triangles(m, mesh_at):
                    if max(a, b2, c) >= len(normals) or max(a, b2, c) >= len(coords):
                        continue
                    if normals[a] is None or normals[b2] is None or normals[c] is None:
                        continue
                    _rasterize(sums, width, height, ((coords[a][0], coords[a][1], normals[a]),
                                                     (coords[b2][0], coords[b2][1], normals[b2]),
                                                     (coords[c][0], coords[c][1], normals[c])))
                counts[kind] += 1

            def per_vertex(bucket, normals):
                if light is None or normals is None:
                    return
                block = m.block(o + 0x100, 0x10)
                if not 0 <= bucket < block.count:
                    return
                sample = m.s32(block.offset(bucket) + 0xC)
                if not 0 <= sample < len(light.vertex):
                    return
                b = light.vertex[sample]
                if b.count != len(normals) or b.stride != 20:
                    return
                terms = [light.words(b, 4 * j, b.count, 20) for j in (1, 2, 3, 4)]
                values = []
                for v, n in enumerate(normals):
                    if n is None:
                        values.append(None)
                        continue
                    s0, s1, s2, s3 = (decode_packed(terms[j][v]) for j in range(4))
                    values.append(tuple(light_of(s0[c], s1[c], s2[c], s3[c], n) for c in range(3)))
                out.vertices[(light.g.resource, sample)] = values

            # the clusters
            clusters = m.block(s + 0xB4, 0xDC)
            cluster_lighting = m.block(o + 0x10C, 8)
            for c in range(clusters.count):
                mesh_index = m.s16(clusters.offset(c) + 0x9C)
                if not 0 <= mesh_index < meshes.count:
                    continue
                normals, mesh_at = normals_of(mesh_index, None)
                if normals is None:
                    counts["skipped"] += 1
                    continue
                second = m.s16(mesh_at + 0x1A)
                if 0 <= second < len(level.vertex) and level.vertex[second].stride == 4 and \
                        level.vertex[second].count == len(normals):
                    lay(mesh_at, normals, level.texcoords(level.vertex[second]), "cluster texels")
                elif c < cluster_lighting.count and m.s16(cluster_lighting.offset(c) + 2) != -1:
                    per_vertex(m.s16(cluster_lighting.offset(c) + 2), normals)
                    counts["cluster vertices"] += 1
            # the instances
            definitions = None
            try:
                record, control, root, pointer = _fixup_resolver(m, m.u32(s + 0x37C) & 0xFFFF, info_at, info_size)
                count = struct.unpack_from(">i", m.tags, control + root + 0xC)[0]
                where = pointer(root + 0x10)
                if where and where[0] == "control" and count > 0:
                    definitions = [m.s16(control + where[1] + k * 0xB8 + 0xB0) for k in range(count)]
                elif where and where[0] == "primary" and count > 0:
                    page = by_segment.get((record["segment"], 0))
                    data = retail.part(page)
                    definitions = [struct.unpack_from(">h", data, where[1] + k * 0xB8 + 0xB0)[0] for k in range(count)]
                else:
                    out.notes.append(f"lightmap {i}: the instance definitions are not found ({count}, {where})")
            except MapError as error:
                out.notes.append(f"lightmap {i}: the collision resource: {error}")
            instances = m.block(s + 0x1B0, 0x78)
            instance_lighting = m.block(o + 0x118, 8)
            texcoord_block = m.block(geometry_at + 0x70, 0x10)
            for k in range(instances.count if definitions else 0):
                at = instances.offset(k)
                values = struct.unpack_from(">13f", m.tags, at)
                rotation = (values[1:4], values[4:7], values[7:10])
                definition = m.s16(at + 0x34)
                if not 0 <= definition < len(definitions) or not 0 <= definitions[definition] < meshes.count:
                    counts["skipped"] += 1
                    continue
                primary = secondary = -1
                if k < instance_lighting.count:
                    primary = m.s16(instance_lighting.offset(k) + 2)
                    secondary = m.s16(instance_lighting.offset(k) + 4)
                if primary == -1 and secondary != -1:
                    counts["probe"] += 1
                    continue
                normals, mesh_at = normals_of(definitions[definition], rotation)
                if normals is None:
                    counts["skipped"] += 1
                    continue
                if primary != -1:
                    per_vertex(primary, normals)
                    counts["instance vertices"] += 1
                    continue
                texcoords_index = m.s16(at + 0x38)
                if not 0 <= texcoords_index < texcoord_block.count:
                    counts["skipped"] += 1
                    continue
                sample = m.s16(texcoord_block.offset(texcoords_index) + 0xC)
                if not 0 <= sample < len(level.vertex) or level.vertex[sample].count != len(normals):
                    counts["skipped"] += 1
                    continue
                lay(mesh_at, normals, level.texcoords(level.vertex[sample]), "instance texels")
            if size:
                out.texels[(tag, i)] = (width, height, sums)
            log(f"lightmap {i} ({m.tag_names.get(bsp_tag, '?').split(chr(92))[-1]}): normals from "
                + ", ".join(f"{v} {k}" for k, v in counts.items()) + f"; {len(sums)} texels have one")
    for note in out.notes:
        log("   " + note)
    return out


def light(c0, c1, c2, c3, normal):
    """s0 + 1.1547 (-x s3 - y s1 + z s2) for one channel, at least 0."""
    x, y, z = normal
    return max(0.0, c0 + FACTOR * (-x * c3 - y * c1 + z * c2))


def along(c0, c1, c2, c3, normal):
    """The light along the normal in the units the bake's exposure was fitted in: half of light(). A surface lit
    evenly over the half of the sky in front of it has linear terms 0.866 x its constant term along its normal, so
    light() gives it exactly twice its constant term; the exposure (h3x_lightmap.py's camera rule, fitted on the
    constant term alone against Xbox 360 screenshots) took that factor in. Halved, such a surface keeps its old
    brightness, and only the light's direction makes a difference: up to 1.5 x where it all comes straight on, down
    to half where it grazes."""
    return 0.5 * light(c0, c1, c2, c3, normal)


light_of = along


def main():
    import h3x_hash
    import h3x_resources as res
    import h3x_textures
    from h3x_map import MapFile
    path = sys.argv[1]
    m = MapFile(path)
    salt = h3x_hash.find_salt(near=(os.path.dirname(os.path.abspath(path)),))
    retail = res.Retail(m, res.Sources(m, os.path.dirname(os.path.abspath(path)), salt))
    parts, _ = res.collect_parts(m)
    by_tag = {}
    for t in h3x_textures.collect(m, with_users=False):
        by_tag.setdefault(t.tag, []).append(t)
    sizes = {}
    for tag, group in m.tag_groups.items():
        if group != "sLdT":
            continue
        d = m.at(m.tag_addresses[tag], 0x58)
        lightmaps = m.block(d + 4, 0x1B4)
        for i in range(lightmaps.count):
            coefficients = m.u32(lightmaps.offset(i) + 0xE0 + 12)
            for t in by_tag.get(coefficients & 0xFFFF, []):
                sizes[(tag, i)] = (t.width, t.height)
    directions = collect(m, retail, parts, sizes, print)
    for key, (width, height, sums) in directions.texels.items():
        up = sum(1 for cell in sums.values() if cell[2] / cell[3] > 0.7)
        side = sum(1 for cell in sums.values() if abs(cell[2] / cell[3]) < 0.3)
        print(f"{key}: {width}x{height}, {len(sums)} texels with a normal: facing up {up}, sideways {side}")
    print(f"per-vertex buffers with normals: {len(directions.vertices)}, "
          f"{sum(len(v) for v in directions.vertices.values())} vertices")


if __name__ == "__main__":
    main()
