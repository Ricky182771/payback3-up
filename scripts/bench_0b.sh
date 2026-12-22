#!/usr/bin/env bash
# bench_0b.sh ETIQUETA — M4 tarea 0b: coste del store desalineado en modo relaxed. LZMA y Opus de
# los conjuntos sueltos ($BUILD/test_lzma, test_opus: modo relaxed) y del build completo, 5 pasadas.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
T="$BUILD/tmp/bench0b"; mkdir -p "$T"
for r in 1 2 3 4 5; do
  "$BUILD/test_lzma" "$GAME_SO" "$ASSETS" "$DECOMP" | tail -1 | sed "s/.*; /$1 lzma suelto: /"
  "$BUILD/test_opus" "$GAME_SO" "$T/opus" | grep "opus_decode rec" | sed "s/^/$1 opus suelto: /"
  "$BUILD/test_lzma_full" "$GAME_SO" "$ASSETS" "$DECOMP" | tail -1 | sed "s/.*; /$1 lzma completo: /"
  "$BUILD/test_opus_full" "$GAME_SO" "$T/opus" | grep "opus_decode rec" | sed "s/^/$1 opus completo: /"
done
