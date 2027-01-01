#!/usr/bin/env bash
# Renders the pictures of the README, the manual and the project page from the simulation itself, without a terminal:
#
#   scripts/render-stills.sh stills [scene...]        Resources/Diorascii_<Name>_<Day|Night>.png  (all scenes if none is named)
#   scripts/render-stills.sh video <scene> <day|night> Resources/Diorascii_<Name>_<Day|Night>.mp4  (10 s, 20 fps, the action at 5 s)
#
# <Name> is the scene's name with a capital; the aquarium is `Sea` for historical reasons. A still is the scene at 100x40 cells
# after 8 seconds (seed 4; the fireplace: seed 7 after 4 seconds, its flames are calmer there), drawn by tools/render/render_frames.mm
# in Menlo with 12x24 pixel cells, 800 px wide, with the rounded corners and the soft shadow of scripts/process-screengrabs.sh, so
# that they look alike whichever way they were made. Because the simulation is deterministic per seed, the same command gives the same
# pictures, and a change to a scene shows up in them (re-render after changing how a scene looks).
#
# This replaces recording a terminal (scripts/process-screengrabs.sh, which cuts stills and videos from screen recordings): use
# it when a scene has changed or a new one is added, and the recordings can not be redone. The two ways give slightly different
# pictures (the terminal's font and cell shape), so do not mix them within the pictures of one page.
#
#   DIORASCII_BUILD=build/dev   the CMake build directory whose libdiorascii_core.a is used (default: build/release, else build/dev);
#                               it is built first
#   DIORASCII_STILL_SEED=4      seed of the world
#   DIORASCII_STILL_AT=8        second of the run the still is taken from
# requires: macOS (CoreGraphics, CoreText, clang++), ImageMagick (magick), and for videos ffmpeg with libx264
set -euo pipefail
cd "$(dirname "$0")/.."

mode="${1:-}"
[ "$mode" = stills ] || [ "$mode" = video ] || { sed -n 2,5p "$0" >&2; exit 2; }
shift
[ "$(uname)" = Darwin ] || { echo "error: the renderer uses CoreText and runs on macOS only" >&2; exit 1; }
command -v magick >/dev/null || { echo "error: ImageMagick (magick) not found" >&2; exit 1; }

build="${DIORASCII_BUILD:-}"
if [ -z "$build" ]; then
  for candidate in build/release build/dev; do [ -d "$candidate" ] && { build="$candidate"; break; }; done
fi
[ -n "$build" ] && [ -d "$build" ] || { echo "error: no build directory (scripts/build.sh dev first, or set DIORASCII_BUILD)" >&2; exit 1; }
cmake --build "$build" --target diorascii_core >/dev/null

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
clang++ -std=c++20 -fobjc-arc -O1 -Wall -Wextra -Isrc -I"$build/src/generated" tools/render/render_frames.mm \
  "$build/src/libdiorascii_core.a" -framework CoreGraphics -framework CoreText -framework ImageIO -framework Foundation \
  -o "$work/render_frames"

size="100x40"
seed="${DIORASCII_STILL_SEED:-4}"
at="${DIORASCII_STILL_AT:-8}"
width=800            # twice the 400 px the README shows it at
radius=22            # corner radius in the still's pixels

# File name part of a scene: the capitalized name, and Sea for the aquarium.
nameOf() { [ "$1" = aquarium ] && echo Sea || echo "$(echo "${1:0:1}" | tr '[:lower:]' '[:upper:]')${1:1}"; }
# Capitalized time of day.
timeOf() { [ "$1" = day ] && echo Day || echo Night; }

# Rounded corners and a shadow around a picture, exactly as process-screengrabs.sh does for its stills.
finish() {  # <in.png> <out.png>
  local w h
  magick "$1" -filter Lanczos -resize "${width}x" "$work/s.png"
  w="$(magick identify -format %w "$work/s.png")"; h="$(magick identify -format %h "$work/s.png")"
  magick "$work/s.png" -alpha set \
    \( -size "${w}x${h}" xc:none -fill white -draw "roundrectangle 0,0 $((w - 1)),$((h - 1)) $radius,$radius" \) \
    -compose DstIn -composite "$work/r.png"
  magick "$work/r.png" \( +clone -background black -shadow 30x13+0+8 \) +swap \
    -background none -gravity center -layers merge +repage -strip \
    -define png:compression-level=9 -define png:compression-strategy=1 "$2"
}

if [ "$mode" = stills ]; then
  scenes=("$@")
  [ ${#scenes[@]} -gt 0 ] || scenes=(aquarium forest desert mountains city moon fireplace)
  for scene in "${scenes[@]}"; do
    s="$seed"; t="$at"
    [ "$scene" = fireplace ] && { s=7; t=4; }
    for time in day night; do
      out="Resources/Diorascii_$(nameOf "$scene")_$(timeOf "$time").png"
      "$work/render_frames" "$scene" "$s" "$size" "$time" full "shot@$t=$work/raw.png"
      finish "$work/raw.png" "$out"
      echo "$out"
    done
  done
else
  scene="${1:-}"; time="${2:-}"
  { [ -n "$scene" ] && { [ "$time" = day ] || [ "$time" = night ]; }; } || { sed -n 2,5p "$0" >&2; exit 2; }
  command -v ffmpeg >/dev/null || { echo "error: ffmpeg not found" >&2; exit 1; }
  s="$seed"; [ "$scene" = fireplace ] && s=7
  args=("f@5")
  for i in $(seq 1 200); do  # 200 pictures, 20 a second, from the second second on
    args+=("shot@$(awk -v i="$i" 'BEGIN { printf "%.2f", 2 + i * 0.05 }')=$work/f$(printf %04d "$i").png")
  done
  "$work/render_frames" "$scene" "$s" "$size" "$time" full "${args[@]}"
  out="Resources/Diorascii_$(nameOf "$scene")_$(timeOf "$time").mp4"
  ffmpeg -v error -y -framerate 20 -i "$work/f%04d.png" -an -vf "scale=1920:-2:flags=lanczos,fps=20" \
    -c:v libx264 -crf 23 -preset slow -pix_fmt yuv420p -movflags +faststart -map_metadata -1 "$out"
  echo "$out"
fi
