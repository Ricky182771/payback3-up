#!/usr/bin/env bash
# contar.sh — mide qué funciones ejecuta el juego, del arranque al final de la primera misión, y reescribe con ellas la lista
# caliente (-O2) de targets/$TARGET.toml. Compila aparte una variante que cuenta llamadas ($BUILD/count, ~7 min). Después hay
# que repetir scripts/reproduce.sh. Entran todas las ejecutadas: el número de llamadas no mide el tiempo.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
C="$BUILD/count"; mkdir -p "$C"
"$BUILD/recomp" --count --hooks="$GEN/hooks.tsv" --hot="$GEN/target_hot.txt" "$GAME_SO" "$GEN" emit all_count ALL | tail -1
cmake -S . -B "$C" -G Ninja -DTARGET="$TARGET" -DFULL_SET=all_count -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang >/dev/null
ninja -C "$C" -j3 pb3_m4 > "$C/build.log" 2>&1 || { tail -30 "$C/build.log"; exit 1; }
# Dos veces: con la caché vacía (el juego genera sus mips y la ciudad) y con ella hecha. Cada arranque pasa por funciones distintas.
rm -rf "$C/cache"
for r in fria caliente; do
  PB3_CACHE="$C/cache" PB3_EXE="$C/pb3_m4" PB3_EVID="m7/$TARGET/conteo" PB3_HUD=0 scripts/m4_run.sh "$C/$r" 900 PB3_INPUT_PLAY="$PWD/scripts/guiones/mision1.txt" \
    PB3_NOTRACE=1 PB3_SHOT_EVERY=100000 PB3_PRESENT=mailbox   # Niri frena a 1 fps la ventana sin foco
  test -s "$C/$r/counts.tsv"
  grep -q '^juego_fin	' "$C/$r/marcas.tsv" || { echo "el guion no llegó al final: la lista quedaría corta"; exit 1; }
done
rm -rf "$C/cache"
python3 -I tools/py/target.py hot "$GAME_SO" "targets/$TARGET.toml" "$GEN" "$C"/{fria,caliente}/counts.tsv --cuota=1 --max=1000000
for r in fria caliente; do cp "$C/$r/counts.tsv" "$ANALYSIS/evidencia/m7/$TARGET/conteo/counts_$r.tsv"; done
