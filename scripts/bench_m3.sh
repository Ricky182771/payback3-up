#!/usr/bin/env bash
# bench_m3.sh BUILD_DIR — M3 tarea 6: LZMA, Opus y arranque (onCreate -> vkCreateInstance, sin
# traza) del build completo en BUILD_DIR, 3 pasadas de cada uno.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
B=$1 T="$BUILD/tmp/bench"; mkdir -p "$T"
for r in 1 2 3; do
  "$B/test_lzma_full" "$GAME_SO" "$ASSETS" "$DECOMP" | tail -1 | sed 's/.*; /lzma: /'
  "$B/test_opus_full" "$GAME_SO" "$T/opus" | grep "opus_decode rec" | sed 's/^/opus: /'
  D=$HOME/.local/share/payback3-pruebas-m3; rm -rf "$D" "$D-ext" "$T/run"; mkdir -p "$D" "$D-ext" "$T/run"
  PB3_DATA="$D" PB3_EXT="$D-ext" PB3_NOTRACE=1 PB3_VK_HOST="$BUILD/m3/vk_host.txt" "$B/pb3_m3" "$GAME_SO" "$BIONIC_SO" \
    "$ASSETS" "$T/run" 60 2>&1 | grep -o "a los [0-9.]* ms" | sed 's/^/arranque: /'
done
