#!/usr/bin/env bash
# port/xbox/build/link-xbox.sh: links the original Xbox's default.xbe from a configured and built Xbox tree
# (build-xbox: halo3_game, halo3_runtime, halo3_sdk, halo3_data, halo3_xbox), following port/probe/winprobe.sh:
#   1. the playable build's unit overrides (port/probe/tu, and units that read port/probe/include through a VFS
#      overlay), recompiled with each unit's own flags from build.ninja;
#   2. the probe extras that fill gaps in the decompiled game (not the PC-only ones: Guide, invites, mouse UI,
#      high-Hz interpolation);
#   3. retail data fillers (port/probe/retailfill: values read from the retail image);
#   4. a trial link listing what is undefined, stubs for it (port/tools/stubgen, datagen), the final link against
#      nxdk's libraries, and cxbe.
# Run inside localhost/halo3-xbox-build with the repository at /src:
#   port/xbox/build/link-xbox.sh [build dir] [retail PE]
# Output: <build>/xbe/default.xbe, with <build>/xbe/link/{undefined.txt,stubs.tsv,halo3.map,...}.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../../.." && pwd)
build=$(cd "${1:-$repo/build-xbox}" && pwd)
retail=${2:-/retail/default.pe}
src=$repo/port/probe
here=$build/xbe
out=$here/link
target=i686-pc-windows-msvc
nxdk=${NXDK_DIR:?NXDK_DIR is not set}
mkdir -p "$out" "$here/obj" "$here/fill" "$build/tools"
[ -f "$retail" ] || { echo "link-xbox: no retail image at $retail" >&2; exit 1; }

for tool in stubgen datagen; do
  if [ ! -x "$build/tools/$tool" ] || [ "$repo/port/tools/$tool/main.odin" -nt "$build/tools/$tool" ]; then
    odin build "$repo/port/tools/$tool" -out:"$build/tools/$tool" -o:speed
  fi
done
retailfill=$here/retailfill
# (upstream v0.9.0 has no retail fillers: its data is in the code; port/probe/retailfill is gone with them)
if [ -f "$src/retailfill/main.odin" ] && { [ ! -x "$retailfill" ] || [ "$src/retailfill/main.odin" -nt "$retailfill" ]; }; then
  odin build "$src/retailfill" -o:speed -out:"$retailfill"
fi

cd "$build"
rel_inc=$(realpath --relative-to="$build" "$repo/include")
block_of() { awk -v key="build $1:" 'index($0, key) == 1 { on = 1; next } on && /^build / { exit } on { print }' build.ninja; }

# 0. The objects CMake built: the game (less the SDK units the port replaces), the runtime, the SDK implementations,
#    the data converters, the console layer and its TLS library (BearSSL, for HTTPS to the Live server).
object_dirs=()
for lib in halo3_game halo3_runtime halo3_sdk halo3_data halo3_xbox halo3_bearssl; do
  [ -d "$build/CMakeFiles/$lib.dir" ] && object_dirs+=("$build/CMakeFiles/$lib.dir")
done
find "${object_dirs[@]}" -name '*.obj' \
  | grep -v '/CMakeFiles/[^/]*\.dir/CMakeC' \
  | awk -v game="$build/CMakeFiles/halo3_game.dir/" '
      FNR == NR { if ($0 !~ /^#/ && NF) units["/" $1] = 1; next }
      index($0, game) == 1 {
        unit = $0; sub(/\.(o|obj)$/, "", unit)
        for (u in units) if (substr(unit, length(unit) - length(u) + 1) == u) next
      }
      { print }' "$repo/port/build/sdk-replaced-units.txt" - \
  | sort > "$out/cmake-objects.txt"
echo "link-xbox: $(wc -l < "$out/cmake-objects.txt") objects from CMake"

# 1. Unit overrides (as winprobe.sh step 1), in two layers: the console's own (port/xbox/override/{tu,include})
#    ahead of the PC port's (port/probe/{tu,include}).
xsrc=$repo/port/xbox/override
mkdir -p "$xsrc/tu" "$xsrc/include"
: > "$out/override-failures.txt"
# (upstream v0.9.0 folded port/probe/include into include/: that layer is used only where it still exists)
{ if [ -d "$src/include" ]; then (cd "$src/include" && find . -name '*.h' | sed 's|^\./||'); fi
  (cd "$xsrc/include" && find . -name '*.h' | sed 's|^\./||'); } \
  | sort -u > "$out/header-overrides.txt"
header_source() { if [ -f "$xsrc/include/$1" ]; then echo "$xsrc/include/$1"; else echo "$src/include/$1"; fi; }
{ printf "{ 'version': 0, 'case-sensitive': 'true', 'roots': [\n"
  sep=
  while IFS= read -r h; do
    printf "%s  { 'type': 'file', 'name': '%s', 'external-contents': '%s' }" "$sep" "$repo/include/$h" "$(header_source "$h")"
    sep=", "
  done < "$out/header-overrides.txt"
  printf "\n] }\n"; } > "$out/header-overlay.yaml"
ninja -t deps 2>/dev/null | awk -v tree="$repo" -v rel_inc="$rel_inc" '
  FNR == NR { h[tree "/include/" $0] = 1; h[rel_inc "/" $0] = 1; next }
  /^[^ ].*: #deps/ { obj = $1; sub(/:$/, "", obj); next }
  /^    / { if (($1 in h) && obj ~ /^CMakeFiles\/halo3_game\.dir/) {
      rel = obj; sub("^CMakeFiles/halo3_game.dir" tree "/tu/", "", rel); sub(/\.obj$/, "", rel); print rel } }' \
  "$out/header-overrides.txt" - | sort -u > "$out/header-units.txt"
# (and port/probe/tu into tu/: likewise)
{ if [ -d "$src/tu" ]; then (cd "$src/tu" && find . -name '*.cpp' | sed 's|^\./||'); fi
  (cd "$xsrc/tu" && find . -name '*.cpp' | sed 's|^\./||')
  cat "$out/header-units.txt"; } | sort -u > "$out/units.txt"
: > "$out/subst.txt"
# Which headers are overridden, and by which layer, is part of every unit's recipe: an override header that is
# removed is not "newer" than anything, and the units compiled against it stayed as they were (the nineteenth test
# disc ran a resource manager built hours earlier with another address window in a header since gone).
headers_sum=$(while IFS= read -r h; do header_source "$h"; done < "$out/header-overrides.txt" | md5sum | cut -c1-12)
jobs_max=${LINK_JOBS:-4}
while IFS= read -r rel <&3; do
  orig=$repo/tu/$rel
  unit=$orig; [ -f "$src/tu/$rel" ] && unit=$src/tu/$rel; [ -f "$xsrc/tu/$rel" ] && unit=$xsrc/tu/$rel
  objrel=CMakeFiles/halo3_game.dir$repo/tu/$rel.obj
  block=$(block_of "$objrel")
  [ -n "$block" ] || { echo "link-xbox: no build block for $rel" >&2; exit 1; }
  get() { printf '%s\n' "$block" | sed -n "s/^  $1 = //p"; }
  overlay=
  grep -qxF "$rel" "$out/header-units.txt" && overlay=" -ivfsoverlay $out/header-overlay.yaml"
  obj=$here/obj/$rel.obj
  mkdir -p "$(dirname "$obj")"
  recipe="$unit$overlay $(get FLAGS) #headers:$headers_sum"
  if [ ! "$obj" -nt "$unit" ] || [ "$(cat "$obj.recipe" 2>/dev/null)" != "$recipe" ] ||
     [ "$(find "$repo/include" "$src/include" "$xsrc/include" "$repo/port/sdk/include" "$repo/port/sdk/xbox-api/include" -newer "$obj" -name '*.h' 2>/dev/null | head -1)" ]; then
    echo "link-xbox: compile $rel${overlay:+ (header overrides)}"
    # (several at once: a change of the override headers recompiles every unit)
    rm -f "$obj.recipe"
    ( if eval "clang++ --target=$target $(get DEFINES) -iquote $(dirname "$orig") -I$xsrc/include -I$src/include$overlay $(get INCLUDES) $(get FLAGS) -c '$unit' -o '$obj'"; then
        printf '%s\n' "$recipe" > "$obj.recipe"
      else
        echo "link-xbox: FAILED $rel" >> "$out/override-failures.txt"
      fi ) &
    while [ "$(jobs -rp | wc -l)" -ge "$jobs_max" ]; do wait -n; done
  fi
  printf '%s\t%s\n' "$build/$objrel" "$obj" >> "$out/subst.txt"
done 3< "$out/units.txt"
wait
echo "link-xbox: $(wc -l < "$out/subst.txt") overrides ($(wc -l < "$out/header-units.txt") through header overrides)"
if [ -s "$out/override-failures.txt" ]; then
  echo "link-xbox: $(wc -l < "$out/override-failures.txt") overrides failed to compile:" >&2
  cat "$out/override-failures.txt" >&2
  exit 1
fi

# 2. Probe extras that fill gaps in the game (compiled like particle_system.cpp, as winprobe.sh does).
block=$(block_of "CMakeFiles/halo3_game.dir$repo/tu/blamlibxbox/particle_system.cpp.obj")
get() { printf '%s\n' "$block" | sed -n "s/^  $1 = //p"; }
: > "$out/extra.txt"
for unit in "$src"/extra/*.cpp; do
  case $(basename "$unit") in
    guide_ingame_ui.cpp|guide_menu.cpp|invite_lobby.cpp|ui_mouse.cpp) continue ;;
  esac
  # the console's own version of an extra, where it has one (port/xbox/override/extra)
  [ -f "$xsrc/extra/$(basename "$unit")" ] && unit=$xsrc/extra/$(basename "$unit")
  obj=$here/obj/extra_$(basename "$unit").obj
  if [ ! "$obj" -nt "$unit" ] || [ "$repo/port/sdk/runtime/port_abi.h" -nt "$obj" ]; then
    echo "link-xbox: compile extra $(basename "$unit")"
    eval "clang++ --target=$target $(get DEFINES) -DHALO3_RELEASE_BUILD=1 -DPORT_XBOX=1 -I$xsrc/include -I$src/include $(get INCLUDES) $(get FLAGS) -include '$repo/port/sdk/runtime/port_abi.h' -iquote '$repo/port/sdk' -c '$unit' -o '$obj'"
  fi
  echo "$obj" >> "$out/extra.txt"
done

# 3. Retail data fillers (as winprobe.sh step 3, 32-bit COFF).
{ cat "$out/extra.txt"
  awk -F'\t' 'FNR == NR { s[$1] = $2; next } ($0 in s) { print s[$0]; next } { print }' "$out/subst.txt" "$out/cmake-objects.txt"
} > "$out/objects-base.txt"
xargs -a "$out/objects-base.txt" llvm-nm --defined-only --extern-only --format=just-symbols 2>/dev/null \
  | sort -u > "$out/defined-base.txt"
sed -E '/^\?/ s/@/!/g; /^\?/! s/^_//' "$out/defined-base.txt" | sort -u > "$out/defined-elf.txt"
: > "$out/fill.txt"
for spec in "$src"/fill/*.spec; do
  [ -e "$spec" ] || continue   # (upstream v0.9.0: no fillers)
  base=$here/fill/$(basename "${spec%.spec}")
  "$retailfill" "$spec" "$retail" "$repo" "$out/defined-elf.txt" > "$base.elf.s" 2> "$base.log" \
    || { cat "$base.log" >&2; exit 1; }
  awk -f "$src/coff-asm.awk" "$base.elf.s" > "$base.s"
  clang --target=$target -c "$base.s" -o "$base.obj"
  echo "$base.obj" >> "$out/fill.txt"
done
if [ -f "$src/fill/aliases.ld" ]; then
  awk -f "$src/coff-aliases.awk" "$src/fill/aliases.ld" > "$here/fill/aliases.s"
  clang --target=$target -c "$here/fill/aliases.s" -o "$here/fill/aliases.obj"
  echo "$here/fill/aliases.obj" >> "$out/fill.txt"
fi
echo "link-xbox: $(wc -l < "$out/fill.txt") fillers"
cat "$out/fill.txt" "$out/objects-base.txt" > "$out/objects.txt"
objects=$out/objects.txt

# 4. Link against nxdk: its C library, Win32 subset, MSVC runtime pieces, hardware, GPU, USB, network and kernel.
nxdk_libs=("$nxdk/lib/libpdclib.lib" "$nxdk/lib/libwinapi.lib" "$nxdk/lib/libxboxrt.lib" "$nxdk/lib/libnxdk_hal.lib"
           "$nxdk/lib/libpbkit.lib" "$nxdk/lib/nxdk_usb.lib" "$nxdk/lib/libnxdk.lib" "$nxdk/lib/libnxdk_net.lib"
           "$nxdk/lib/libnxdk_automount_d.lib"
           "$nxdk/lib/libc++.lib" "$nxdk/lib/xboxkrnl/libxboxkrnl.lib")
# The stack is the main thread's and that of every thread created without a size (cxbe copies
# it to the XBE; nxdk's CreateThread uses it for size 0): 512 KB as the Halo CE console build's,
# not the 360's 64 KB, until the x86 code's use is measured.
# /include:_automount_d_drive is nxdk's own (lib/nxdk/Makefile): the initializer that mounts D:,
# the disc or the folder the XBE runs from, is linked only when asked for by name.
# (build 94) /opt:ref leaves out the functions nothing refers to (each game function is a section of its own); noicf:
# two functions with the same code keep their own addresses, which the game may compare. The order file lists the
# functions a frame runs, the busiest first (from profiles of the console program): together they stay in fewer pages
# and cache lines. A name in it that is gone is only a warning.
# /opt:ref does not see a function that is reached only through its import pointer (__imp__name: the game's headers
# declare the C library as imported, and here it is part of the program). lld leaves such a function out and the
# pointer leads to the program's header, so each of them is asked for by name: kept, from the first link's
# "locally defined symbol imported" warnings. xbe_import_check.py makes sure below.
kept=()
order=()
[ -s "$repo/port/xbox/build/function-order.txt" ] && order=(/order:@"$repo/port/xbox/build/function-order.txt" /ignore:4037)
link() {
  local output=$1; shift
  lld-link /nologo /machine:x86 /subsystem:windows /fixed /base:0x00010000 /stack:0x80000 \
    /include:_automount_d_drive /merge:.edata=.edataxb /safeseh:no /nodefaultlib /demangle:no /force:multiple \
    /opt:ref /opt:noicf "${order[@]}" "${kept[@]}" \
    /out:"$output" @"$objects" "$@" "${nxdk_libs[@]}"
}
link "$out/trial.exe" /force:unresolved /errorlimit:0 > "$out/trial.log" 2>&1 || true
grep -o 'undefined symbol: .*' "$out/trial.log" | sed 's/undefined symbol: //' | sort -u > "$out/undefined.txt"
echo "link-xbox: $(wc -l < "$out/undefined.txt") undefined symbols"
# (build 99) the functions nobody has are known, and nothing calls them; a new one is a call into nothing at run time (an
# inline function defined in one unit only, which a build with a profile no longer emits there): the build stops
if ! LC_ALL=C comm -23 <(LC_ALL=C sort -u "$out/undefined.txt") <(LC_ALL=C sort -u "$repo/port/xbox/build/undefined-known.txt") > "$out/undefined-new.txt" \
  || [ -s "$out/undefined-new.txt" ]; then
  echo "link-xbox: FAILED: called, but defined nowhere (known ones: port/xbox/build/undefined-known.txt):"
  cat "$out/undefined-new.txt"
  rm -f "$here/default.xbe"
  exit 1
fi
xargs -a "$objects" llvm-objdump -r > "$out/relocs.txt"
xargs -a "$objects" llvm-nm --defined-only --extern-only --format=just-symbols 2>/dev/null | sort -u > "$out/defined.txt"
owners=$repo/metadata/matching/data-owners.tsv
"$build/tools/stubgen" coff "$out/undefined.txt" "$out/relocs.txt" "$owners" "$out/defined.txt" "$out/aliases.ld" "$out/stubs.tsv" \
  > /dev/null 2> "$out/stubgen-list.log"
awk -F'\t' '$1 == "data" { print $2 }' "$out/stubs.tsv" > "$out/data-stubs.txt"
"$build/tools/datagen" survey "$out/data-stubs.txt" "$retail" "$repo" > "$out/retail-data.tsv" 2> "$out/retail-data.log"
"$build/tools/stubgen" coff "$out/undefined.txt" "$out/relocs.txt" "$owners" "$out/defined.txt" "$out/aliases.ld" "$out/stubs.tsv" \
  "$out/retail-data.tsv" > "$out/stubs.s" 2> "$out/stubgen.log"
cat "$out/stubgen.log"
clang --target=$target -c "$out/stubs.s" -o "$out/stubs.obj"
grep -o 'locally defined symbol imported: [^ ]*' "$out/trial.log" | sed 's/.*: //' | sort -u > "$out/imported.txt" || true
[ -s "$out/imported.txt" ] || { echo "link-xbox: the first link names no imported functions"; exit 1; }
sed 's/^/\/include:/' "$out/imported.txt" > "$out/imported.rsp"
kept=(@"$out/imported.rsp")
echo "link-xbox: $(wc -l < "$out/imported.txt") functions kept for their import pointers"
link "$here/halo3.exe" "$out/stubs.obj" /map:"$out/halo3.map" > "$out/link.log" 2>&1 || { tail -30 "$out/link.log"; exit 1; }
# (build 98) the game's zeroed data that is committed only as it is touched: its ranges into the program (nx_demand.c)
python3 "$repo/port/xbox/tools/xbe_demand_table.py" "$here/halo3.exe" "$out/halo3.map" "$objects" \
  "$repo/port/xbox/build/function-order.txt" || exit 1
# Aligned SSE accesses (movaps, mulps ...) to globals off a 16-byte boundary: a general protection fault on the console
# wherever the data's layout happens to put such a global, so the build stops here with the variables' names
# (port/xbox/tools/xbe_sse_alignment_check.py; the fix is 16-byte alignment on the variable's declaration)
if ! python3 "$repo/port/xbox/tools/xbe_sse_alignment_check.py" --objdump llvm-objdump "$here/halo3.exe" "$out/halo3.map" \
  > "$out/sse-alignment.log" 2>&1; then
  cat "$out/sse-alignment.log"
  rm -f "$here/default.xbe"
  echo "link-xbox: FAILED: aligned SSE accesses to globals that are not on a 16-byte boundary (above)"
  exit 1
fi
head -1 "$out/sse-alignment.log"
if ! python3 "$repo/port/xbox/tools/xbe_import_check.py" "$here/halo3.exe" "$out/halo3.map"; then
  rm -f "$here/default.xbe"
  echo "link-xbox: FAILED: import pointers that lead nowhere (above)"
  exit 1
fi
"$nxdk/tools/cxbe/cxbe" -OUT:"$here/default.xbe" -TITLE:"Halo 3" -MODE:retail "$here/halo3.exe" > "$out/cxbe.log" 2>&1 \
  || { cat "$out/cxbe.log"; exit 1; }
# cxbe limits the title to 64 MB; a 128 MB console's upper memory is the game's pool (nx_kernel.c reserve_pool_high)
python3 "$repo/port/xbox/tools/xbe_flags.py" "$here/default.xbe" "${TITLE_ID:-4D5307E6}"
ls -la "$here/halo3.exe" "$here/default.xbe"
echo "link-xbox: $here/default.xbe"
