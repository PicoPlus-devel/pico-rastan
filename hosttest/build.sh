#!/usr/bin/env bash
# Build the host harnesses:
#   hosttest/ra_host     - the Rastan core (CPUs, sound board, video, ROM loader)
#
# The core in rastan/ has no Pico dependencies; this compiles it for Linux
# with ASan. Drop -fsanitize=address (and use -O2) for timing measurements:
#   OPT="-O2" hosttest/build.sh
# With SDL2 installed (libsdl2-dev), ra_host also gets live mode (--live,
# hosttest/host_sdl.c): a window, sound and the keyboard.
set -euo pipefail
cd "$(dirname "$0")/.."

SDL=()
if pkg-config --exists sdl2 2>/dev/null; then
  SDL=(-DHOST_SDL=1 $(pkg-config --cflags sdl2))
  SDL_LIBS=$(pkg-config --libs sdl2)
  echo "SDL2 $(pkg-config --modversion sdl2) found: ra_host with live mode (--live)"
else
  SDL_LIBS=
  echo "SDL2 not found: ra_host without live mode (install libsdl2-dev for --live)"
fi

OPT=${OPT:--O1 -g -fsanitize=address -fno-omit-frame-pointer}
COMMON=(
  $OPT -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
  -D_DEFAULT_SOURCE -DRA_M68K_PROFILE=1 ${DEFS:-}
  -I rastan -I rastan/musashi -I third_party/miniz -I pico_shared
  -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_DEFLATE_APIS
  -DMINIZ_NO_ZLIB_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES
)
CFLAGS=("${COMMON[@]}" -std=c11)
# Musashi's generated code is not warning-free
MUSASHI_FLAGS=(-Wno-unused-variable -Wno-unused-function -Wno-unused-but-set-variable -Wno-implicit-fallthrough)

C_SRC=(
  rastan/z80.c
  rastan/ra.c
  rastan/ra_sets.c
  rastan/ra_load.c
  rastan/ra_video.c
  rastan/ra_sound.c
  rastan/ra_input.c
  rastan/ym2151.c
  rastan/msm5205.c
  rastan/romload.c
  rastan/ra_flash.c
  pico_shared/flashstore_core.c
  third_party/miniz/miniz.c
)
MUSASHI=(
  rastan/musashi/m68kcpu.c
  rastan/musashi/m68kops.c
)

mkdir -p hosttest/obj
OBJS=()
for f in "${C_SRC[@]}"; do
  o="hosttest/obj/$(basename "$f" .c).o"
  gcc "${CFLAGS[@]}" -c "$f" -o "$o"
  OBJS+=("$o")
done
for f in "${MUSASHI[@]}"; do
  o="hosttest/obj/$(basename "$f" .c).o"
  gcc "${CFLAGS[@]}" "${MUSASHI_FLAGS[@]}" -c "$f" -o "$o"
  OBJS+=("$o")
done
gcc "${CFLAGS[@]}" "${SDL[@]}" -c hosttest/ra_host.c -o hosttest/obj/ra_host.o
HOSTOBJ=(hosttest/obj/ra_host.o)
if [ ${#SDL[@]} -gt 0 ]; then
  gcc "${CFLAGS[@]}" "${SDL[@]}" -c hosttest/host_sdl.c -o hosttest/obj/host_sdl.o
  HOSTOBJ+=(hosttest/obj/host_sdl.o)
fi
gcc "${CFLAGS[@]}" "${HOSTOBJ[@]}" "${OBJS[@]}" $SDL_LIBS -lm -o hosttest/ra_host
echo "built hosttest/ra_host"
