#!/usr/bin/env bash
# meta_prueba.sh INFORME — M8 1: los metadatos de targets/$TARGET.meta, sacados del pipeline completo (Ghidra), dan sin Ghidra
# EXACTAMENTE el mismo C++. Necesita $GEN/recomp/all emitido por reproduce.sh (paso 7) y deja el informe con los dos diff.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
R=$1 M="targets/$TARGET.meta" G="$BUILD/m8/gen_meta"
python3 -I tools/py/meta.py exportar "$GEN" "$GAME_SO" "$M"
rm -rf "$G"; mkdir -p "$G"
python3 -I tools/py/meta.py generar "$M" "$GAME_SO" "$G"
"$BUILD/recomp" --hooks="$G/hooks.tsv" --hot="$G/target_hot.txt" "$GAME_SO" "$G" emit all ALL | tail -1
{ echo "# M8 1: C++ generado con los metadatos ($M) frente al del pipeline completo con Ghidra"
  echo "metadatos: $(wc -c < "$M") bytes, sha256 $(sha256sum "$M" | cut -c1-16)"
  for f in entries.tsv switches.tsv hooks.tsv target_hot.txt; do cmp "$GEN/$f" "$G/$f" && echo "$f: idéntico"; done
  echo "C++: $(ls "$G/recomp/all" | wc -l) ficheros, $(du -sb "$G/recomp/all" | cut -f1) bytes"
  diff -r "$GEN/recomp/all" "$G/recomp/all" && echo "diff -r del C++: VACÍO"; } | tee "$R"
grep -q "diff -r del C++: VACÍO" "$R"
rm -rf "$G"
