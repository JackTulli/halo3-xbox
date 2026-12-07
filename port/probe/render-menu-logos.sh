#!/usr/bin/env bash
# Frame each vector like its retail texture before embedding it in the title.
set -euo pipefail
out=$1
src=${2:-$(dirname "$0")/extra}
render() {
  local svg=$src/$1 png=$out/$2.png framed=$out/${2}_framed.svg
  [[ -f $svg ]] || return 0
  if [[ -s $png && $png -nt $svg && $png -nt ${BASH_SOURCE[0]} ]]; then return; fi
  sed -e "$5" -e "$6" "$svg" > "$framed"
  if command -v rsvg-convert >/dev/null; then
    rsvg-convert -w "$3" -h "$4" "$framed" -o "$png"
  else
    inkscape "$framed" --export-type=png --export-width="$3" --export-height="$4" \
      --export-background-opacity=0 --export-filename="$png"
  fi
}
render halo-3-menu-press.svg h3_hd_logo 2048 256 \
  's/width="1880" height="275"/width="2048" height="256"/' \
  's/viewBox="-124 -125 7520 1100"/viewBox="-100 -32 7520 940"/'
render bungie-halo-3-menu.svg bungie_hd_logo 992 384 \
  's/width="903" height="354"/width="992" height="384"/' \
  's/viewBox="-9 -9 903 354"/viewBox="-1.5 -1.5 885 342.58"/'
