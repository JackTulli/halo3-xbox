"""h3x_zones.py: a borrowed bitmap entry loads where the surface it now serves does.

The converter keeps the pictures it makes (a ground's colours, a wall's baked albedo, a sky's panorama) in bitmap tags
whose own data nothing draws, bump maps mostly. A campaign level is loaded a zone set at a time, and each zone's
manifest names the resources it needs: the borrowed entry stood in its old owner's zones, so that in the others the
picture was never loaded and the surface was drawn without it. (A multiplayer map has a single zone set.)

follow() gives every borrowed entry the zones of what it stands for: the bitmap whose place in the material it took, or
the sky's own model. It changes the manifests' bits in the map's tags, in place.

Alone, for a map already converted:  h3x_zones.py <retail map> <converted map>
"""
import struct
import sys

from h3x_map import MANIFEST, MANIFEST_BLOCKS, MapFile


def resources_of(m):
    """{tag index: its resources}"""
    out = {}
    for index in range(m.resources.count):
        out.setdefault(m.resource(index)["owner"] & 0xFFFF, []).append(index)
    return out


def vectors(m):
    """Every manifest's bit vectors: (offset of the words, their count)."""
    for field, _ in MANIFEST_BLOCKS:
        block = m.block(m.zone + field, MANIFEST)
        for i in range(block.count):
            for k in (0, 2, 3):
                words = m.block(block.offset(i) + k * 12, 4)
                yield (words.at, words.count) if words.count else (0, 0)


def follow(m, pairs, log=print):
    """pairs: (borrowed resource, [resources whose zones it is to have]). Returns the patches made: (offset, bytes)."""
    owners = {}
    for host, drivers in pairs:
        owners.setdefault(host, set()).update(drivers)
    spans, patches, gained, lost = list(vectors(m)), [], 0, 0
    for host, drivers in owners.items():
        if not drivers:
            log(f"zones: {m.resource_name(m.resource(host))}: what it stands for has no zones: left where it was")
            continue
        for at, count in spans:
            if host // 32 >= count:
                continue
            word = at + host // 32 * 4
            old = struct.unpack_from(">I", m.tags, word)[0]
            wanted = any(d // 32 < count and struct.unpack_from(">I", m.tags, at + d // 32 * 4)[0] >> (d % 32) & 1 for d in drivers)
            new = old | 1 << (host % 32) if wanted else old & ~(1 << (host % 32))
            if new != old:
                struct.pack_into(">I", m.tags, word, new)
                patches.append((word, struct.pack(">I", new)))
                gained, lost = gained + (new > old), lost + (new < old)
    log(f"zones: {len(owners)} borrowed entries now load with what they stand for: {gained} manifests gained one, {lost} lost one")
    return patches


def pairs_of(m, by_tag, handles, hosts):
    """handles: (offset of a texture entry's bitmap handle, the new handle); hosts: {tag index: resource}."""
    out = []
    for at, new in handles:
        old = struct.unpack_from(">I", m.tags, at)[0]
        if new & 0xFFFF in hosts and old not in (0, 0xFFFFFFFF, new):
            out.append((hosts[new & 0xFFFF], by_tag.get(old & 0xFFFF, [])))
    return out


def rewrite(path, patches):
    """Patches (offsets in the tags) written into a finished map, with its checksum and its identity made anew."""
    import hashlib

    import h3x_hash
    from h3x_resources import IDENTITY
    m = MapFile(path)
    tags, header, start = bytearray(m.tags), m.header, m.tags_offset + m.deltas[2]
    if start != m.section_range(2)[0]:
        sys.exit("h3x_zones: the tags are not where their section is")
    m.close()
    for at, data in patches:
        tags[at:at + len(data)] = data
    resource_hash, tags_hash = bytes(header[0x330:0x344]), hashlib.sha1(tags).digest()
    header[0x330:0x36C] = resource_hash + tags_hash + hashlib.sha1(IDENTITY + resource_hash + tags_hash).digest()
    header[0x16C:0x174] = hashlib.sha1(IDENTITY + b" timestamp" + resource_hash + tags_hash).digest()[:8]
    with open(path, "r+b") as f:
        for at, data in patches:
            f.seek(start + at)
            f.write(data)
        f.seek(len(header))
        struct.pack_into(">I", header, 0x2C4, h3x_hash.xor_words(f.read(), 0))
        f.seek(0)
        f.write(header)


def main():
    import h3x_sky
    import h3x_textures
    retail, made = MapFile(sys.argv[1]), MapFile(sys.argv[2])
    if len(retail.tags) != len(made.tags):
        sys.exit("h3x_zones: not the same map's tags")
    by_tag = resources_of(retail)
    o = retail.at(retail.tags_header_va, 0x28)
    bitmaps = {t.tag for t in h3x_textures.collect(retail)}
    salts = {}
    o = retail.at(retail.tags_header_va, 0x28)
    count, instances = struct.unpack_from(">iI", retail.tags, o + 8)
    io = retail.at(instances, count * 8)
    for i in range(count):
        salts[struct.unpack_from(">H", retail.tags, io + i * 8 + 2)[0] << 16 | i] = i
    a = struct.unpack(f">{len(retail.tags) // 4}I", retail.tags[:len(retail.tags) // 4 * 4])
    b = struct.unpack(f">{len(made.tags) // 4}I", made.tags[:len(made.tags) // 4 * 4])
    pairs = []
    for index, (x, y) in enumerate(zip(a, b)):
        if x != y and x in salts and y in salts and salts[x] in bitmaps and salts[y] in bitmaps:
            for host in by_tag[salts[y]]:
                pairs.append((host, by_tag[salts[x]]))
                print(f"  {made.tag_names[salts[y]]} for {made.tag_names[salts[x]]}")
    for tag, name in h3x_sky.skies(made):
        materials = made.block(made.at(made.tag_addresses[tag], 0x64 + 0x84) + 0x48, 0x24)
        held = made.u32(materials.offset(0) + 8)
        if held in salts:
            pairs += [(host, by_tag.get(tag, [])) for host in by_tag[salts[held]]]
            print(f"  {made.tag_names[salts[held]]} for the sky {name}")
    # (from the retail manifests, so that a second run changes nothing more)
    patches = []
    for at, count in vectors(retail):
        if retail.tags[at:at + count * 4] != made.tags[at:at + count * 4]:
            made.tags[at:at + count * 4] = retail.tags[at:at + count * 4]
            patches.append((at, bytes(retail.tags[at:at + count * 4])))
    patches += follow(made, pairs)
    retail.close()
    made.close()
    rewrite(sys.argv[2], patches)


if __name__ == "__main__":
    main()
