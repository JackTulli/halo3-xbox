"""(build 102) The level's sky as one picture: h3x_resources.py --sky-panorama WxH.

The console draws a gradient in place of a level's sky model (its dome, its layers of cloud, the far mountains: dozens
of blended surfaces over the whole screen, the slowest thing the NV2A could be given). With this option the sky's
model is painted into a picture, all the way round and from --sky-elevation's lower to its upper angle, as seen from
--sky-eye (h3x_skybake.py), and the renderer lays that one picture over the gradient (port/xbox/render/xr_game.c).

The picture takes the place of a bump map that gets no data (as the terrains' colours do: h3x_terrain.py); the sky's
render model says where it is: the first material's tag reference, whose name's length is 0 in every cache file, holds
the bitmap tag's handle and its name the picture's number in the group.
"""

import hashlib
import os
import struct
import subprocess
import sys

import h3x_native
import h3x_terrain


def add_arguments(parser):
    parser.add_argument("--sky-panorama", default="", metavar="WxH", help="(build 102) the level's skies painted into pictures of this size (DXT5)")
    parser.add_argument("--sky-small", default="", metavar="WxH", help="the size for the skies --sky-small-for names (cinematics')")
    parser.add_argument("--sky-small-for", action="append", default=[], metavar="TEXT", help="a sky whose tag name holds TEXT is made at --sky-small")
    parser.add_argument("--sky-without", action="append", default=[], metavar="TEXT", help="no picture for a sky whose tag name holds TEXT")
    parser.add_argument("--sky-elevation-for", action="append", default=[], metavar="TEXT=LOW,HIGH", help="(build 110) other angles for a sky whose tag "
                        "name holds TEXT; the renderer knows it by its gradient (xr_game.c: panorama_low)")
    parser.add_argument("--sky-more-for", action="append", default=[], metavar="TEXT=ARGS", help="(build 110) more arguments for that sky's painter")
    parser.add_argument("--sky-elevation", default="-8,56", metavar="LOW,HIGH", help="degrees (the renderer's own: xr_game.c)")
    parser.add_argument("--sky-eye", default="0,0,0", metavar="X,Y,Z", help="where the sky is seen from")
    parser.add_argument("--sky-skip", default="skydome,sky_dome,fx_", metavar="TEXT,...", help="materials left out (the dome is the gradient's)")
    parser.add_argument("--sky-light", type=float, default=1.0, help="how bright (in linear light)")
    parser.add_argument("--sky-dome", action="append", default=[], metavar="TEXT=RRGGBB,RRGGBB",
                        help="the gradient's colours, overhead and at the horizon, under a sky whose tag name holds TEXT (or is it)")
    parser.add_argument("--sky-night", action="append", default=[], metavar="TEXT",
                        help="a sky whose tag name holds TEXT: over 25 degrees up only what glows is laid over the gradient (a "
                             "starry dome's black background made a dark ring round the picture's upper edge)")
    parser.add_argument("--sky-eye-for", action="append", default=[], metavar="TEXT=X,Y,Z", help="--sky-eye for one sky")
    parser.add_argument("--sky-light-for", action="append", default=[], metavar="TEXT=LIGHT", help="--sky-light for one sky")
    parser.add_argument("--sky-cache", default="", metavar="FOLDER", help="keeps the pictures made, for the next conversion")


def skies(m):
    return [(tag, m.tag_names.get(tag, "?")) for tag, group in sorted(m.tag_groups.items())
            if group == "mode" and "\\sky" in m.tag_names.get(tag, "").lower()]


def of_sky(rules, name, fallback):
    """the value of the first TEXT=VALUE whose TEXT is the end of the sky's tag name, else is in it"""
    pairs = [rule.split("=", 1) for rule in rules]
    for text, value in pairs:
        if name.endswith("\\" + text):
            return value
    return next((value for text, value in pairs if text in name), fallback)


def word_565(text):
    red, green, blue = (int(text[i:i + 2], 16) for i in (0, 2, 4))
    return (red * 31 + 127) // 255 << 11 | (green * 63 + 127) // 255 << 5 | (blue * 31 + 127) // 255


def size_of(text):
    width, height = (int(v) for v in text.split("x"))
    if any(v < 8 or v > 2048 or v & (v - 1) for v in (width, height)):
        raise ValueError(f"--sky-panorama {text}: powers of two from 8 to 2048")
    return width, height


OBJECT_MODEL = 0x34     # (an object definition's model reference)


def painter_command():
    """h3x_skybake.py in a process of its own (a frozen package has no Python to give the file to: converter_main.py)"""
    if getattr(sys, "frozen", False):
        return [sys.executable, "--worker", "h3x_skybake"]
    return [sys.executable, "-B", os.path.join(os.path.dirname(os.path.abspath(__file__)), "h3x_skybake.py")]


def own_tags(m, log):
    """--drop-painted-skies: the skies' models, which the console does not draw once they are painted, and the pictures
    that only their materials name. (A tag's blocks stand in a map before its root; what stands just after a root may be
    the root's own, so both tags count as users there. A picture or a compiled shader names no pictures.)"""
    import bisect
    o = m.at(m.tags_header_va, 0x28)
    count, instances = struct.unpack_from(">iI", m.tags, o + 8)
    io = m.at(instances, count * 8)
    group_count, group_address = struct.unpack_from(">iI", m.tags, o)
    go = m.at(group_address, group_count * 16)
    names = [bytes(m.tags[go + k * 16:go + k * 16 + 4]).decode("latin-1") for k in range(group_count)]
    group, handles, roots = {}, {}, []
    for i in range(count):
        g, salt, address = struct.unpack_from(">HHI", m.tags, io + i * 8)
        if address and g < group_count:
            group[i] = names[g]
            roots.append((m.at(address), i))
            if names[g] == "bitm" or names[g].startswith("rm"):
                handles[salt << 16 | i] = i
    roots.sort()
    keys = [at for at, _ in roots]
    users = {}
    for word, value in enumerate(struct.unpack(f">{len(m.tags) // 4}I", m.tags[:len(m.tags) // 4 * 4])):
        used = handles.get(value)
        if used is None:
            continue
        at = word * 4
        k = bisect.bisect_right(keys, at) - 1
        near = [roots[k + 1][1]] if k + 1 < len(roots) else []
        if k >= 0 and at - keys[k] < 0x180 and group[roots[k][1]] not in ("bitm", "pixl", "vtsh"):
            near.append(roots[k][1])
        users.setdefault(used, set()).update(u for u in near if u != used and group[u] not in ("ugh!", "zone", "play"))
    # (the models of the objects in the scenario's own list of skies: another with "sky" in its name may be a scenery)
    scenario = next(tag for tag, g in group.items() if g == "scnr")
    listed = m.block(m.at(m.tag_addresses[scenario], 0x40) + 0x30, 20)
    objects = {m.u32(listed.offset(i) + 12) & 0xFFFF for i in range(listed.count)}
    models = set()
    for tag in objects:
        if tag in m.tag_addresses:
            model = m.u32(m.at(m.tag_addresses[tag]) + OBJECT_MODEL + 12) & 0xFFFF
            if group.get(model) == "hlmt":
                models.add(m.u32(m.at(m.tag_addresses[model]) + 12) & 0xFFFF)
    models = {tag for tag in models if group.get(tag) == "mode"}
    materials = {i for i, by in users.items() if group[i] != "bitm" and by and by <= models}
    pictures = {i for i, by in users.items() if group[i] == "bitm" and by and by <= materials | models}
    log(f"--drop-painted-skies: {len(models)} of {listed.count} skies' models, {len(materials)} materials and {len(pictures)} pictures of theirs alone")
    return models | pictures


def make(m, textures, parts, retail, cuts, options, log, taken=()):
    """({host resource: (bytes, width, height, levels, format word, (its kind))}, patches)"""
    if not options.sky_panorama:
        return {}, []
    import importlib.util
    if importlib.util.find_spec("numpy") is None or importlib.util.find_spec("PIL") is None:
        raise SystemExit("--sky-panorama: the painter needs numpy and Pillow (python3 -m pip install numpy pillow)")
    from PIL import Image
    import numpy as np
    path = options.input
    cache = options.sky_cache or os.path.dirname(os.path.abspath(options.output))
    os.makedirs(cache, exist_ok=True)
    o = m.at(m.tags_header_va, 0x28)
    count, instances = struct.unpack_from(">iI", m.tags, o + 8)
    io = m.at(instances, count * 8)
    salts = {i: struct.unpack_from(">H", m.tags, io + i * 8 + 2)[0] for i in range(count)}
    pool = [cut for cut in h3x_terrain.hosts(parts, cuts) if cut.resource not in taken and cut.texture.image == 0]
    stem = os.path.splitext(os.path.basename(path))[0]
    rows, jobs, domes = [], [], []
    for number, (tag, name) in enumerate(skies(m)):
        if any(text in name for text in options.sky_without):
            continue
        size = options.sky_small if options.sky_small and any(text in name for text in options.sky_small_for) else options.sky_panorama
        eye, light = of_sky(options.sky_eye_for, name, options.sky_eye), of_sky(options.sky_light_for, name, str(options.sky_light))
        dome = of_sky(options.sky_dome, name, "")
        if dome:
            materials = m.block(m.at(m.tag_addresses[tag], 0x64 + 0x84) + 0x48, 0x24)
            zenith, horizon = (word_565(v) for v in dome.split(","))
            if materials.count > 1 and struct.unpack_from(">II", m.tags, materials.offset(1) + 4) == (0, 0):
                domes.append((materials.offset(1) + 4, struct.pack(">II", 0, zenith << 16 | horizon)))
                log(f"sky {name.split(chr(92))[-1]}: its gradient {dome}")
            else:
                log(f"sky {name.split(chr(92))[-1]}: no room for its gradient's colours: the level's")
        angles, more = of_sky(options.sky_elevation_for, name, options.sky_elevation), of_sky(options.sky_more_for, name, "")
        key = hashlib.md5(repr((size, angles, eye, options.sky_skip, light, *([more] if more else []),
                                os.path.getsize(path))).encode()).hexdigest()[:10]
        prefix = os.path.join(cache, f"{stem}.sky.{key}")
        rows.append((number, tag, name, size, f"{prefix}_{number}.png"))
        if not os.path.exists(rows[-1][4]):
            jobs.append(painter_command() + [
                path, prefix, "--sky", str(number), "--size", size, f"--el={angles}", f"--eye={eye}", *more.split(),
                "--skip", options.sky_skip, "--light", light, "--maps-dir", options.maps_dir or os.path.dirname(path)])
    running = []
    while jobs or running:
        while jobs and len(running) < max(1, options.jobs):
            running.append(subprocess.Popen(jobs.pop(0), stdout=subprocess.DEVNULL))
        if running.pop(0).wait():
            raise SystemExit("--sky-panorama: a sky could not be painted")
    out, patches = {}, domes
    for number, tag, name, size, picture in rows:
        short = name.split("\\")[-1]
        if not os.path.exists(picture):
            log(f"sky {short}: no picture (its geometry has no data in this map)")
            continue
        image = Image.open(picture).convert("RGBA")
        width, height = image.size
        pixels = np.asarray(image)
        covered = float(pixels[..., 3].mean()) / 255.0
        if covered < 0.004:
            log(f"sky {short}: nothing on it")
            continue
        if not pool:
            log(f"sky {short}: no bitmap tag is free to hold its picture")
            continue
        encoded = picture[:-4] + ".dxt5"
        if any(text in name for text in options.sky_night):
            encoded = picture[:-4] + ".night.dxt5"
            low, high = (float(v) for v in options.sky_elevation.split(","))
            rows_up = int(height * (high - 25.0) / (high - low))
            pixels = pixels.copy()
            glow = np.minimum(pixels[:rows_up, :, :3].max(axis=2).astype(np.int32) * 4, 255).astype(np.uint8)
            pixels[:rows_up, :, 3] = np.minimum(pixels[:rows_up, :, 3], glow)
        if not os.path.exists(encoded):
            planes = [pixels[..., channel].tobytes() for channel in range(4)]
            rows_ = h3x_native.encode_plain("DXT5", width, height, planes)
            with open(encoded, "wb") as f:
                f.write(h3x_native.lay_out_level("DXT5", width, height, rows_, False))
        with open(encoded, "rb") as f:
            data = f.read()
        host = pool.pop()
        options.sky_hosts = getattr(options, "sky_hosts", ()) + ((host.resource, tag),)
        out[host.resource] = (data, width, height, 1, h3x_native.format_word("DXT5"), ("DXT5 (a sky's picture)", "bake"))
        material = m.block(m.at(m.tag_addresses[tag], 0x64 + 0x84) + 0x48, 0x24)
        at = material.offset(0)
        if struct.unpack_from(">II", m.tags, at + 4) != (0, 0):
            log(f"sky {short}: its first material's name is not empty: left out")
            del out[host.resource]
            continue
        patches.append((at + 4, struct.pack(">II", 0, salts[host.texture.tag] << 16 | host.texture.tag)))
        log(f"sky {short}: {width}x{height} DXT5, {len(data)} bytes, {covered * 100:.0f}% covered, held by {host.texture.tag_name}")
    return out, patches
