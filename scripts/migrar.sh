#!/usr/bin/env bash
# migrar.sh APK|CARPETA [--desde=VERSIÓN] [--rehacer] [--solo-target] — una versión nueva del juego, de los APK a un port validado
# (docs/MIGRACION.md). Se puede repetir: salta lo que ya está hecho. Se para con 3 si algo hay que resolverlo a mano.
#   --desde=V       target del que se parte (por defecto, el más reciente de los demás que tenga datos en generated/)
#   --rehacer       repite la extracción y el análisis aunque ya estén
#   --solo-target   acaba en targets/<versión>.toml: ni compila ni valida
# Los tiempos de cada fase van a $ANALYSIS/evidencia/m7/migracion/<versión>/tiempos.tsv.
set -euo pipefail
cd "$(dirname "$0")/.."
APK= DESDE= REHACER=0 SOLO=0
for a in "$@"; do case $a in
  --desde=*) DESDE=${a#*=};; --rehacer) REHACER=1;; --solo-target) SOLO=1;;
  -*) echo "opción desconocida: $a"; exit 2;; *) APK=$(realpath "$a");; esac; done
[ -n "$APK" ] || { sed -n '2,8p' "$0"; exit 2; }
TARGET=$(python3 -I tools/py/apk.py version "$APK"); export TARGET
source scripts/env.sh
if [ -z "$DESDE" ]; then
  for t in $(ls targets/*.toml | grep -v manual | xargs -n1 basename -s .toml | sort -V); do
    [ "$t" = "$TARGET" ] || [ ! -f "generated/$t/functions.json" ] || DESDE=$t; done
fi
[ -f "targets/$DESDE.toml" ] && [ -f "generated/$DESDE/functions.json" ] || { echo "falta una versión de partida con target y análisis (--desde=V; TARGET=V scripts/reproduce.sh la prepara)"; exit 2; }
EVM="$ANALYSIS/evidencia/m7/migracion/$TARGET"; mkdir -p "$EVM" "$GEN/m3" "$BUILD/tmp"
echo "== Payback 3 $TARGET, a partir de la $DESDE"
fase() {   # fase NOMBRE FICHERO_QUE_DEJA ORDEN...: con él ya hecho se salta
  local n=$1 f=$2 t0 r=0; shift 2
  if [ -n "$f" ] && [ -e "$f" ] && { [ $REHACER = 0 ] || [ "$f" -nt "$EVM/.inicio" ]; }; then echo "-- $n: ya está"; return; fi
  echo "-- $n"; t0=$EPOCHREALTIME
  set +e; ( set -e; "$@" ); r=$?; set -e   # con "|| r=$?" bash no pararía en un fallo a mitad de la función
  printf '%s\t%s\t%.1f\t%d\n' "$(date '+%F %T')" "$n" "$(echo "$EPOCHREALTIME - $t0" | tr , . | bc)" $r >> "$EVM/tiempos.tsv"
  return $r
}
[ -e "$EVM/.inicio" ] && [ $REHACER = 0 ] || touch "$EVM/.inicio"
A="$ANALYSIS/$TARGET"; JAVA=sources/net/apex_designs/pb3/PaybackActivity.java

extraer() { rm -rf "$A/ext.tmp" "$A/ext"; mkdir -p "$A"; python3 -I tools/py/apk.py extrae "$APK" "$A/ext.tmp"; mv "$A/ext.tmp" "$A/ext"; }
fase extraer "$A/ext" extraer
if otro=$(python3 -I tools/py/target.py elegir "$GAME_SO" --historicas 2>/dev/null) && [ "$otro" != "$TARGET" ]; then echo "este .so ya es el de la versión $otro"; exit 2; fi
descomprimir() { rm -rf "$DECOMP"; python3 -I tools/py/descomprime.py "$ASSETS" "$DECOMP" > "$EVM/descomprime.txt"; tail -1 "$EVM/descomprime.txt"; }
fase descomprimir "$DECOMP" descomprimir
java_() {   # jadx sale con error si alguna clase no se puede leer; aquí solo importa la del juego
  rm -rf "$A/jadx"; jadx --no-res -j 3 --log-level error -d "$A/jadx" "$A/base.apk" > "$EVM/jadx.log" 2>&1 || true
  test -s "$A/jadx/$JAVA"
}
ln -sfn "$([ -d "$APK" ] && echo "$APK/base.apk" || echo "$APK")" "$A/base.apk"
fase jadx "$A/jadx/$JAVA" java_
herramientas() { cmake -S . -B "$BUILD" -G Ninja -DTARGET="$TARGET" -DTERCEROS="$TERCEROS" -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang > "$EVM/cmake.log" && ninja -C "$BUILD" -j3 relocdump recomp | tail -1; }
fase herramientas "" herramientas
fase ghidra "$GEN/functions.json" scripts/ghidra.sh "$GEN/functions.json"
analizar() {
  "$BUILD/relocdump" "$GAME_SO" > "$GEN/relocs.tsv"
  python3 -I tools/py/reconcile.py "$GAME_SO" "$GEN/functions.json" "$GEN/relocs.tsv" "$GEN/entries.json" | tail -1 | cut -c1-200
  python3 -I tools/py/export_tsv.py "$GEN" "$GAME_SO"
  "$BUILD/recomp" "$GAME_SO" "$GEN" coverage | tail -3 | tee "$EVM/cobertura.txt"
  grep -q '100.0000% traducibles), 0 mnem' "$EVM/cobertura.txt" || { echo "hay instrucciones que el recompilador no traduce: docs/MIGRACION.md, 3"; return 1; }
}
fase analizar "" analizar
imports() { awk -F'\t' '$4 ~ /@/{sub(/@.*/,"",$4); print $4}' "$1" | sort -u; }
nativos() { grep -o '"Java_[^"]*"' "$1" | sort -u; }
{ echo "imports nuevos:"; comm -13 <(imports "generated/$DESDE/relocs.tsv") <(imports "$GEN/relocs.tsv")
  echo "imports que ya no están:"; comm -23 <(imports "generated/$DESDE/relocs.tsv") <(imports "$GEN/relocs.tsv")
  echo "métodos nativos de Java nuevos (docs/MIGRACION.md, 3):"; comm -13 <(nativos "generated/$DESDE/functions.json") <(nativos "$GEN/functions.json"); } | tee "$EVM/imports.txt"
python3 -I tools/py/assets_diff.py "$ANALYSIS/$DESDE" "$A" > "$EVM/assets.txt"; tail -1 "$EVM/assets.txt"

D="$ANALYSIS/$DESDE"; SOV=split_config.arm64_v8a/lib/arm64-v8a/libpayback3.so
emparejar() {
  python3 -I tools/py/migrar.py "targets/$DESDE.toml" "$D/ext/$SOV" "generated/$DESDE" "$D/ext/base/assets" \
    "targets/$TARGET.toml" "$GAME_SO" "$GEN" "$ASSETS" --version="$TARGET" --java-vieja="$D/jadx/$JAVA" --java-nueva="$A/jadx/$JAVA" \
    --manual="targets/$TARGET.manual.toml" > "$EVM/migrar.txt" || { r=$?; cat "$EVM/migrar.txt"; return $r; }
  cat "$EVM/migrar.txt"; cp "$GEN"/{emparejamiento,migracion}.tsv "$EVM/"
}
[ -f "targets/$TARGET.manual.toml" ] && [ -s "$EVM/revision_inicial.tsv" ] || NUEVA=1
# Con el TOML ya escrito no se repite (borraría el conteo de contar.sh), salvo que haya respuestas manuales más nuevas.
HECHO="targets/$TARGET.toml"; [ ! "targets/$TARGET.manual.toml" -nt "$HECHO" ] || HECHO=
r=0; fase emparejar "$HECHO" emparejar || r=$?
[ -z "${NUEVA:-}" ] || cp "$GEN/revision.tsv" "$EVM/revision_inicial.tsv"
[ $r = 0 ] || { echo "Resuelve lo pendiente en targets/$TARGET.manual.toml y repite la misma orden: docs/MIGRACION.md, 4"; exit $r; }
resolver() { python3 -I tools/py/target.py resolve "$GAME_SO" "targets/$TARGET.toml" "$GEN" "$GEN/target.tsv" --assets="$ASSETS" --sin-cache; }
fase resolver "" resolver
# M8: los metadatos que lleva el paquete (sin Ghidra en el equipo del usuario) y su auditoría: nada de 12 bytes seguidos del .so.
metadatos() { python3 -I tools/py/meta.py exportar "$GEN" "$GAME_SO" "targets/$TARGET.meta" && python3 -I tools/py/meta.py auditar 12 "$GAME_SO" "targets/$TARGET.meta"; }
fase metadatos "" metadatos
[ $SOLO = 0 ] || { echo "targets/$TARGET.toml listo"; exit 0; }
if [ -d "$APK" ]; then
  export APKS="$APK"
else
  export APKS="$BUILD/tmp/apks"
  mkdir -p "$APKS"
  ln -sfn "$APK" "$APKS/base.apk"
fi
fase validar "" scripts/reproduce.sh ${SIN_MOVIL:+--sin-movil}
awk -F'\t' '{t[$2]=$3; if(!($2 in o)) o[$2]=++n} END{for(k in t) printf "%d\t%s\t%s s\n", o[k], k, t[k]}' "$EVM/tiempos.tsv" | sort -n | cut -f2-
