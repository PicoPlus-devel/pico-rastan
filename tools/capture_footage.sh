#!/usr/bin/env bash
# Takes the pictures tools/mkartwork.py lays out from your own ROM set (the
# set is not part of this project, so neither are pictures of the game):
#
#   tools/capture_footage.sh <romroot> <outdir>
#
# <romroot> holds the folder RASTAN as on the SD card. The host harness plays
# the game with the input of tools/screenshots.sh; each picture is a 320x240
# PPM. The frames were chosen with rastan (World, Rev 1); another version may
# show something else at the same frame. To change a part of the artwork,
# copy another frame over its name.
#
# From pico-ddragon's tools/capture_footage.sh.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,12p "$0"; exit 1; }
roms=$1
out=$2
work="$out/frames"
mkdir -p "$work"

[ -x hosttest/ra_host ] || hosttest/build.sh
./hosttest/ra_host "$roms" rastan 3001 60 "$work" --coin 600 --start 700 --play 800 > /dev/null 2>&1

grab() { cp "$work/$1" "$out/$2.ppm"; echo "$1 -> $out/$2.ppm"; }
grab frame_00120.ppm title   # theme 0 badge: the Rastan logo
grab frame_01800.ppm left    # theme 1: Rastan leaping
grab frame_03000.ppm middle  # theme 1: a fight
grab frame_02400.ppm right   # theme 1: the cave
