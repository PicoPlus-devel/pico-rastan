#!/usr/bin/env bash
# Makes the screenshots of the README (docs/screenshots/*.png) from your own
# ROM set with the host harness:
#
#   hosttest/build.sh
#   tools/screenshots.sh <romroot>      # the folder with RASTAN
#
# The title of the attract mode, then the game played with scripted input (a
# coin, start, then mostly right, attacking and jumping), doubled to 640x480.
#
# From pico-ddragon's tools/screenshots.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
ROMROOT=${1:?usage: tools/screenshots.sh <romroot>}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
mkdir -p docs/screenshots
./hosttest/ra_host "$ROMROOT" rastan 3001 60 "$OUT/run" --coin 600 --start 700 --play 800 > /dev/null 2>&1
shot() { # <frame> <name>
  local f
  f=$(printf '%s/run/frame_%05d' "$OUT" "$1")
  python3 hosttest/ppm2png.py --x2 "$f.ppm" > /dev/null
  mv "$f.png" "docs/screenshots/$2.png"
}
shot 120 rastan-title
shot 1200 rastan-cliffs
shot 2400 rastan-cave
shot 3000 rastan-fight
ls -l docs/screenshots
