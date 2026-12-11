#!/usr/bin/env python3
"""Finds call loops made by the link's order: a name that nxdk's libraries define but that the game's link took
from one of its own objects (the objects come first), where that definition calls something that calls the same
name back. Two such loops stopped the first test discs before their first line:

    Sleep (nxdk) -> SleepEx (port/sdk/kernel/xapi_io.c, ahead of nxdk's) -> Sleep
    time (Havok's hkSolverTimeDate.cpp, ahead of nxdk's) -> _time64 (the console layer) -> time

    link_cycles.py <build-xbox/xbe/link> [--nxdk /opt/nxdk]

Reads halo3.map and objects.txt there; needs llvm-nm and llvm-ar. Run inside localhost/halo3-xbox-build.
Reports the overridden names and every loop of two or three calls through them.
"""

import argparse
import collections
import os
import re
import shutil
import subprocess
import sys
import tempfile

LIBS = ["libpdclib", "libwinapi", "libxboxrt", "libnxdk_hal", "libpbkit", "nxdk_usb", "libnxdk", "libnxdk_net",
        "libnxdk_automount_d"]


def tool(name):
    for candidate in (name, name + "-22", name + "-19"):
        if shutil.which(candidate):
            return candidate
    sys.exit(f"{name} not found")


def symbols(nm, path, undefined):
    flag = "-u" if undefined else "--defined-only"
    out = subprocess.run([nm, flag, "--extern-only", path], capture_output=True, text=True).stdout
    result = set()
    for line in out.splitlines():
        parts = line.split()
        if not parts or line.endswith(":"):
            continue
        name = parts[-1]
        if not undefined and (len(parts) < 3 or parts[-2] not in "TDBRC"):
            continue
        result.add(name)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("link")
    parser.add_argument("--nxdk", default=os.environ.get("NXDK_DIR", "/opt/nxdk"))
    args = parser.parse_args()
    nm, ar = tool("llvm-nm"), tool("llvm-ar")

    # where the link got each symbol: "object.obj" or "lib:member.obj"
    chosen = {}
    for line in open(os.path.join(args.link, "halo3.map"), errors="replace"):
        m = re.match(r"\s*000[0-9a-f]:[0-9a-f]{8}\s+(\S+)\s+[0-9a-f]{16}\s+(.*\S)\s*$", line)
        if m:
            chosen.setdefault(m.group(1), m.group(2))

    # the game's objects by base name
    paths = collections.defaultdict(list)
    for line in open(os.path.join(args.link, "objects.txt")):
        path = line.strip().strip('"')
        if path:
            paths[os.path.basename(path)].append(path)
    stubs = os.path.join(args.link, "stubs.obj")
    if os.path.exists(stubs):
        paths["stubs.obj"].append(stubs)

    # nxdk's archive members, extracted
    work = tempfile.mkdtemp()
    members = {}
    nxdk_defined = collections.defaultdict(set)
    for lib in LIBS:
        archive = os.path.join(args.nxdk, "lib", lib + ".lib")
        if not os.path.exists(archive):
            continue
        where = os.path.join(work, lib)
        os.makedirs(where)
        subprocess.run([ar, "x", archive], cwd=where)
        for member in os.listdir(where):
            members[f"{lib}:{member}"] = os.path.join(where, member)
            for name in symbols(nm, os.path.join(where, member), False):
                nxdk_defined[name].add(f"{lib}:{member}")

    cache = {}

    def calls(owner):
        """the undefined symbols of an object or archive member named as the map names it"""
        if owner not in cache:
            found = set()
            if owner in members:
                found = symbols(nm, members[owner], True)
            else:
                for path in paths.get(owner, []):
                    found |= symbols(nm, path, True)
            cache[owner] = found
        return cache[owner]

    overridden = sorted(name for name, owner in chosen.items()
                        if name in nxdk_defined and ":" not in owner and owner != "<absolute>"
                        and not name.startswith(("??_C@", "__real@", "__xmm@")))
    print(f"{len(overridden)} names nxdk defines that the link took from the game's own objects")
    loops = set()
    for name in overridden:
        first = chosen[name]
        for second_name in calls(first):
            second = chosen.get(second_name)
            if not second or second == "<absolute>":
                continue
            if name in calls(second) and second != first:
                loops.add((name, first, second_name, second))
            for third_name in calls(second) if second != first else ():
                third = chosen.get(third_name)
                if third and third not in (first, second, "<absolute>") and name in calls(third):
                    loops.add((name, first, second_name, second, third_name, third))
    if not loops:
        print("no call loops through them")
    for loop in sorted(loops, key=lambda l: (len(l), l)):
        steps = [f"{loop[i]} [{loop[i + 1]}]" for i in range(0, len(loop), 2)]
        print("LOOP: " + " -> ".join(steps) + f" -> {loop[0]}")
    shutil.rmtree(work, ignore_errors=True)
    return 1 if loops else 0


if __name__ == "__main__":
    sys.exit(main())
