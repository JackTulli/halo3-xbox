#!/usr/bin/env bash
# port/xbox/render/programs/build.sh: compiles the renderer's NV2A vertex programs (*.vp, NV_vertex_program text) to the
# tables the renderer includes (*.inl, four words an instruction), with nxdk's vp20compiler. The tables are checked in:
# this runs only when a program changes, inside localhost/halo3-xbox-build (which has the compiler's sources, not its
# binary):
#   docker run --rm -v <repository>:/src -w /src localhost/halo3-xbox-build port/xbox/render/programs/build.sh
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
nxdk=${NXDK_DIR:-/opt/nxdk}
tool=$(mktemp -d)/vp20compiler
(cd "$nxdk/tools/vp20compiler" && cc -O1 -w -I. -o "$tool" main.c nvvertparse.c prog_instruction.c)
for program in "$here"/*.vp; do
  table=${program%.vp}.inl
  {
    echo "/* $(basename "$table"): generated from $(basename "$program") by port/xbox/render/programs/build.sh. Do not edit. */"
    # (the compiler copies the program's comment lines, and warns on stderr where it renumbers an attribute)
    tr -d '\r' < "$program" > "$tool.in"
    "$tool" "$tool.in" 2> "$tool.log"
  } > "$table.new"
  # every instruction came out: the compiler stops without an error code at a line it cannot parse
  wanted=$(grep -c '^[A-Z][A-Z0-9]* .*;' "$tool.in" || true)
  got=$(grep -c '^0x' "$table.new" || true)
  if [ "$wanted" != "$got" ]; then
    echo "build.sh: $(basename "$program"): $wanted instructions, $got compiled" >&2
    cat "$tool.log" >&2
    exit 1
  fi
  mv "$table.new" "$table"
  echo "build.sh: $(basename "$table"): $got instructions"
done
