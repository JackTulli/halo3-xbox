#!/usr/bin/env python3
"""xbe_sse_alignment_check.py <halo3.exe> <halo3.map> [--objdump PATH] [--list]

The console build's static check for aligned SSE accesses to globals that are not on a 16-byte boundary: the
Pentium III's packed SSE moves and arithmetic (movaps, movntps, andps ... maxps, cmpps, shufps, unpck*ps) fault on a
memory operand that is not a multiple of 16, and the compiler emits them for the game's 16-byte vector types
(__vector4, XMMATRIX, Havok's) wherever it believes the operand aligned, including through casts of globals declared
with less (render_water.cpp's g_water_inverse_view_projection_matrix). Where such a global lands depends on the size
of all the data ahead of it, so any change anywhere can move it off the boundary. An instruction whose operand is an
absolute address (a global, or a global plus a constant) is checked here, in the linked program; one through a
register (stack, heap, pools) is only counted (--list names the functions). Exit status 1 when a global is
misaligned."""
import argparse
import bisect
import re
import subprocess
import sys
from collections import Counter

ALIGNED = ("movaps", "movntps", "addps", "subps", "mulps", "divps", "andps", "andnps", "orps", "xorps", "minps",
           "maxps", "shufps", "unpcklps", "unpckhps", "sqrtps", "rcpps", "rsqrtps")


def load_map(path):
    symbols = []
    pattern = re.compile(r"^\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s+(?:f\s+)?(?:i\s+)?(\S+)?")
    for line in open(path, errors="replace"):
        m = pattern.match(line)
        if m:
            symbols.append((int(m.group(2), 16), m.group(1), m.group(3) or ""))
    symbols.sort()
    return symbols


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("exe")
    parser.add_argument("map")
    parser.add_argument("--objdump", default="objdump")
    parser.add_argument("--list", action="store_true", help="name the functions with register-relative accesses")
    args = parser.parse_args()
    symbols = load_map(args.map)
    addresses = [s[0] for s in symbols]

    def name(address):
        at = bisect.bisect_right(addresses, address) - 1
        return (symbols[at][1], address - symbols[at][0], symbols[at][2]) if at >= 0 else ("?", 0, "")

    disassembly = subprocess.run([args.objdump, "-d", "--no-show-raw-insn", args.exe], capture_output=True, text=True,
                                 errors="replace").stdout
    instruction = re.compile(r"^\s*([0-9a-f]+):\s+(\w+)\s+(.*)$")
    absolute = re.compile(r"(?<![\w%(])0x([0-9a-f]+)(?=,|\s*$)")
    bad, checked, stack, pointer = [], 0, 0, Counter()
    for line in disassembly.splitlines():
        m = instruction.match(line)
        if not m or m.group(2) not in ALIGNED and not (m.group(2).startswith("cmp") and m.group(2).endswith("ps")):
            continue
        operands = m.group(3)
        if "%xmm" not in operands:
            continue
        memory = [o for o in operands.split(",") if not o.strip().startswith("%xmm") and not o.strip().startswith("$")]
        if not memory:
            continue
        text = ",".join(memory).strip()
        if "(" not in text:
            a = absolute.search(text)
            if not a:
                continue
            checked += 1
            target = int(a.group(1), 16)
            if target % 16:
                bad.append((int(m.group(1), 16), m.group(2), target))
        elif "%esp" in text or "%ebp" in text:
            stack += 1
        else:
            pointer[name(int(m.group(1), 16))[0]] += 1
    print(f"aligned SSE accesses: {checked} to globals (absolute addresses), {stack} on the stack, "
          f"{sum(pointer.values())} through other registers in {len(pointer)} functions")
    for at, op, target in bad:
        function, offset, obj = name(at)
        variable, voffset, vobj = name(target)
        print(f"MISALIGNED: {at:08x} {op} of {target:08x} = {variable}+{voffset:#x} ({vobj}), in {function}+{offset:#x} ({obj})")
    if args.list:
        for function, count in pointer.most_common():
            print(f"  {count:5d}  {function}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
