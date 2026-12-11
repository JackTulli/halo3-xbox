#!/usr/bin/env python3
"""Runs the port's own byte-order code (port/data: cache_swap.cpp, resource_swap.cpp,
geometry_swap.cpp, the code the console runs on the header, the tags and every resource page as
it comes off the disc) over a retail map and over the map h3x_resources.py made from it, on
this computer, and compares what comes out.

    h3x_swapcheck.py <retail.map> <converted.map> [--maps-dir DIR] [--build-dir DIR]

It compiles the three sources into a shared library with the host's g++ (a few seconds, kept in
--build-dir, by default a folder in the system's temporary directory), then for each map, in a
process of its own:

  - port_cache_swap_header and port_cache_swap_tags, as cache_file_header_to_host and
    cache_file_tags_to_host do at a map load;
  - port_resource_swap_page on every page that holds a part of a resource, as
    cache_file_resource_page_to_host does when the pager has read a page
    (include/cache/cache_file_byte_swap.h);
  - a digest of every part's bytes afterwards.

A repacked (stage 1) map passes when both maps convert without a bounds or layout error, the
counters agree (resources, blocks, vertices, indices, animation data ...), and every part of
every resource holds the same converted bytes in both: the console's code then sees no
difference between the retail pages and the new ones.
"""

import argparse
import ctypes
import hashlib
import json
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

SOURCES = ("cache_swap.cpp", "resource_swap.cpp", "geometry_swap.cpp")
RESOURCE_STATS = ("resources", "paged_blocks", "paged_elements", "vertex_buffers", "vertices", "index_buffers", "indices",
                  "animation_members", "animation_codecs", "functions", "mopp_codes", "opaque_data", "opaque_bytes",
                  "absent_buffers", "bounds_errors", "layout_errors", "first_error_resource", "first_error_kind",
                  "first_error_value")
TAG_STATS = ("group_count", "instance_count", "swapped_instances", "null_instances", "unknown_group_instances",
             "unknown_group_fourcc", "swapped_blocks", "swapped_interops", "swapped_functions", "swapped_phmo_mopps",
             "swapped_mesh_mopps", "swapped_zone_resources", "bounds_errors", "first_error_tag_index", "first_error_fourcc",
             "first_error_va", "first_error_struct_idx", "first_error_field_off", "double_swaps", "uncovered_bytes",
             "uncovered_runs", "private_blocks")


class ZoneView(ctypes.Structure):
    _fields_ = [("tag_buffer", ctypes.c_void_p), ("tag_base_address", ctypes.c_uint32), ("tag_size", ctypes.c_uint32),
                ("zone", ctypes.c_void_p), ("layout", ctypes.c_void_p)]


def build_library(build_dir):
    data = (os.environ.get("H3X_PORT_DATA") or os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data")))
    sources = [os.path.join(data, name) for name in SOURCES]
    stamp = hashlib.sha1()
    for path in sources + [os.path.join(data, "cache_swap_tables.inc")]:
        with open(path, "rb") as f:
            stamp.update(f.read())
    os.makedirs(build_dir, exist_ok=True)
    library = os.path.join(build_dir, f"libh3swap-{stamp.hexdigest()[:12]}.so")
    if not os.path.exists(library):
        # PORT_MS_ABI empty: the functions take this computer's calling convention, which ctypes speaks
        subprocess.run(["g++", "-std=c++17", "-O1", "-shared", "-fPIC", "-DPORT_MS_ABI=", "-o", library] + sources, check=True)
    return library


def run_one(path, maps_dir, library, lengths_path, out_path):
    from h3x_verify import Reader
    reader = Reader(path, maps_dir)
    lib = ctypes.CDLL(library)
    lib.port_cache_swap_tags.restype = ctypes.c_int
    lib.port_resource_zone_view_init.restype = ctypes.c_int
    lib.port_resource_swap_page.restype = ctypes.c_int
    result = {}

    header = ctypes.create_string_buffer(bytes(reader.m.h), 0x3000)
    lib.port_cache_swap_header(header)
    tags = ctypes.create_string_buffer(bytes(reader.t), len(reader.t))
    tag_stats = (ctypes.c_uint32 * len(TAG_STATS))()
    result["tags_ok"] = lib.port_cache_swap_tags(header, tags, 1, tag_stats)
    result["tag_stats"] = dict(zip(TAG_STATS, tag_stats))
    view = ZoneView()
    result["view_ok"] = lib.port_resource_zone_view_init(header, tags, ctypes.byref(view))

    parts = reader.part_lengths()
    with open(lengths_path) as f:
        lengths = {tuple(int(x) for x in key.split(":")): value for key, value in json.load(f).items()}
    by_page = {}
    for (segment, tier), (page, offset, length, record) in parts.items():
        if page >= 0:
            by_page.setdefault(page, []).append((segment, tier, offset))
    stats = (ctypes.c_uint32 * len(RESOURCE_STATS))()
    pages_ok = 0
    failed_pages = []
    digests = {}
    for page in sorted(by_page):
        data = reader.page_data(page)
        buffer = ctypes.create_string_buffer(data, len(data)) if data else ctypes.create_string_buffer(1)
        ok = lib.port_resource_swap_page(ctypes.byref(view), page, buffer, len(data), 1, stats)
        pages_ok += bool(ok)
        if not ok:
            failed_pages.append(page)
        swapped = buffer.raw[:len(data)]
        for segment, tier, offset in by_page[page]:
            length = lengths.get((segment, tier), 0)
            digests[f"{segment}:{tier}"] = hashlib.sha1(swapped[offset:offset + length]).hexdigest()
        reader.cache.pop(page, None)
    result["pages"] = len(by_page)
    result["pages_ok"] = pages_ok
    result["failed_pages"] = failed_pages[:20]
    result["resource_stats"] = dict(zip(RESOURCE_STATS, stats))
    result["digests"] = digests
    with open(out_path, "w") as f:
        json.dump(result, f)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("retail")
    parser.add_argument("converted")
    parser.add_argument("--maps-dir")
    parser.add_argument("--build-dir", default=os.path.join(tempfile.gettempdir(), "h3x_swapcheck"))
    parser.add_argument("--one", nargs=4, metavar=("MAP", "MAPS_DIR", "LENGTHS", "OUT"), help=argparse.SUPPRESS)
    args = parser.parse_args()
    library = build_library(args.build_dir)
    if args.one:
        run_one(args.one[0], args.one[1], library, args.one[2], args.one[3])
        return 0

    from h3x_verify import Reader
    maps_dir = args.maps_dir or os.path.dirname(os.path.abspath(args.retail))
    retail = Reader(args.retail, maps_dir)
    lengths = {f"{segment}:{tier}": length for (segment, tier), (page, offset, length, record) in retail.part_lengths().items()
               if page >= 0}
    results = []
    with tempfile.TemporaryDirectory() as scratch:
        lengths_path = os.path.join(scratch, "lengths.json")
        with open(lengths_path, "w") as f:
            json.dump(lengths, f)
        for index, (path, folder) in enumerate(((args.retail, maps_dir),
                                                (args.converted, os.path.dirname(os.path.abspath(args.converted))))):
            out = os.path.join(scratch, f"{index}.json")
            subprocess.run([sys.executable, os.path.abspath(__file__), args.retail, args.converted, "--build-dir", args.build_dir,
                            "--one", path, folder, lengths_path, out], check=True)
            with open(out) as f:
                results.append(json.load(f))
    old, new = results
    failures = []

    def check(ok, text):
        print(("ok    " if ok else "FAIL  ") + text)
        if not ok:
            failures.append(text)

    for name, r in (("retail", old), ("converted", new)):
        t, s = r["tag_stats"], r["resource_stats"]
        check(r["tags_ok"] == 1 and t["bounds_errors"] == 0 and r["view_ok"] == 1,
              f"{name}: the tags convert ({t['swapped_instances']} tags, {t['swapped_blocks']} blocks, "
              f"{t['swapped_zone_resources']} resources' control data; {t['bounds_errors']} bounds errors)")
        check(r["pages_ok"] == r["pages"] and s["bounds_errors"] == 0 and s["layout_errors"] == 0,
              f"{name}: all {r['pages']} pages convert ({s['resources']} resource parts, {s['paged_elements']} block elements, "
              f"{s['vertices']} vertices, {s['indices']} indices, {s['animation_members']} animations; "
              f"{s['bounds_errors']} bounds errors, {s['layout_errors']} layout errors"
              + (f", first: resource {s['first_error_resource']} kind {s['first_error_kind']}" if s["bounds_errors"] + s["layout_errors"] else "")
              + ")")
    tag_keys = [k for k in TAG_STATS if k not in ("first_error_va", "first_error_struct_idx", "first_error_field_off", "swapped_blocks")]
    fewer = old["tag_stats"]["swapped_blocks"] - new["tag_stats"]["swapped_blocks"]
    # --drop-flocks empties the scenario's flocks block: it and the blocks of its elements are no longer walked
    import struct as _struct
    from h3x_map import MapFile as _MapFile
    flocks = []
    for path in (args.retail, args.converted):
        m = _MapFile(path)
        scenario = next((tag for tag, group in m.tag_groups.items() if group == "scnr"), None)
        flocks.append(_struct.unpack_from(">i", m.tags, m.at(m.tag_addresses[scenario], 0x640) + 0x60C)[0] if scenario is not None else 0)
        m.close()
    emptied = flocks[0] > 0 and flocks[1] == 0
    # (h3_swapfixups.py) a split texture made whole takes a whole texture's fix-up list (h3x_cut.py whole_fixups):
    # its own list, if no other resource named it, is walked no more
    named = []
    for path in (args.retail, args.converted):
        m = _MapFile(path)
        lists = set()
        for index in range(m.resources.count):
            record = m.resource(index)
            if record["fixup_count"] > 0 and record["fixups"]:
                lists.add(record["fixups"])
        named.append(lists)
        m.close()
    unnamed = len(named[0] - named[1])
    if emptied:
        tag_keys = [k for k in tag_keys if k not in ("uncovered_bytes", "uncovered_runs", "private_blocks")]
    unequal = [k for k in tag_keys if old["tag_stats"][k] != new["tag_stats"][k]]
    check(not unequal and (0 <= fewer <= 1 + unnamed or (emptied and fewer > 0)),
          "the tag conversion's counters are the same for both maps"
          + (f" (not: {', '.join(unequal)})" if unequal else "")
          + (f" ({unnamed} fix-up lists of textures made whole named by no resource now)" if unnamed else "")
          + (" (but for one block fewer: the list of shared files, now empty)" if fewer == 1 else
             f" (but for {fewer} blocks fewer: the list of shared files and the scenario's {flocks[0]} flocks, now empty)" if fewer > 1 else ""))
    # textures that were cut down (stage 2a) have new parts: h3x_texcheck.py checks those
    import h3x_textures
    from h3x_map import MapFile
    shapes = []
    for path in (args.retail, args.converted):
        m = MapFile(path)
        shapes.append({(t.tag_name, t.image): ((t.width, t.height, t.levels, t.split, t.primary_size, t.secondary_size, t.d3d_format),
                                               t.record["segment"]) for t in h3x_textures.collect(m, with_users=False)})
        m.close()
    cut = {segment for key, (shape, segment) in shapes[0].items() if shapes[1].get(key, (None,))[0] != shape}
    # any other resource whose control data changed was rewritten on purpose (stripped geometry: h3x_geometry_check.py)
    rewritten = set()
    both = [MapFile(args.retail), MapFile(args.converted)]
    infos = [h3x_textures.fixup_information(m)[0] for m in both]
    for index in range(both[0].resources.count):
        r = both[0].resource(index)
        if r["valid"] and r["segment"] >= 0 and r["segment"] not in cut:
            a = infos[0] + r["control_offset"]
            b = infos[1] + r["control_offset"]
            if bytes(both[0].tags[a:a + r["control_size"]]) != bytes(both[1].tags[b:b + r["control_size"]]):
                rewritten.add(r["segment"])
    # the geometry of a baked lightmap: its per-vertex lighting is rewritten (h3x_lightmap.py)
    import struct
    for tag, group in both[0].tag_groups.items():
        if group == "sLdT":
            d = both[0].at(both[0].tag_addresses[tag], 0x58)
            block = both[0].block(d + 4, 0x1B4)
            for i in range(block.count):
                o = block.offset(i)
                handle = both[0].u32(o + 0x130 + 0x7C)
                if handle != 0xFFFFFFFF and bytes(both[0].tags[o + 8:o + 12]) != bytes(both[1].tags[o + 8:o + 12]):
                    rewritten.add(both[0].resource(handle & 0xFFFF)["segment"])
    for m in both:
        m.close()
    texture_counters = ("resources", "opaque_data", "opaque_bytes", "absent_buffers") if cut else ()
    # parts left out on purpose (textures without data, sound, --drop) have no digest, or one of no bytes, in the new map
    empty = hashlib.sha1(b"").hexdigest()
    left_out = {int(key.split(":")[0]) for key in old["digests"] if new["digests"].get(key, empty) == empty}
    cut |= rewritten
    if left_out - cut or rewritten:
        # whole resources of other kinds are gone (--drop): their vertices, indices, animations are not counted
        texture_counters = tuple(k for k in RESOURCE_STATS if "error" not in k)
    differ = [k for k in RESOURCE_STATS if old["resource_stats"][k] != new["resource_stats"][k] and k not in texture_counters]
    check(not differ, "the page conversion's counters are the same for both maps"
          + (f" (not: {', '.join(differ)})" if differ else "")
          + (f" (but for the counts of parts and of bytes not converted, which the {len(cut)} cut-down textures change)" if cut else ""))
    cut |= left_out
    kept = {key: digest for key, digest in old["digests"].items() if int(key.split(":")[0]) not in cut}
    kept_new = {key: digest for key, digest in new["digests"].items() if int(key.split(":")[0]) not in cut}
    same = sum(1 for key, digest in kept.items() if kept_new.get(key) == digest)
    check(same == len(kept) == len(kept_new),
          f"after conversion every part{' that is no cut-down texture' if cut else ''} holds the same bytes in both maps "
          f"({same} of {len(kept)} parts)")
    print()
    print("ALL CHECKS PASSED" if not failures else f"{len(failures)} CHECKS FAILED")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
