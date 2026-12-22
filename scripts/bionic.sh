#!/usr/bin/env bash
# bionic.sh — tarea 1 de M3: libbionic.so (libm + rand/qsort/strto* de libc) por el
# mismo pipeline que el juego (reconcile -> recomp), con --ns=bionic para que conviva
# con libpb3 en el mismo proceso.  Salida: generated/comun/bionic/ (no va a git).
# Desde M8 se construye desde el código fuente de AOSP (tools/libc/build_bionic_aosp.sh, fuentes de scripts/terceros.sh),
# no desde libm.a/libc.a del NDK, por las licencias (THIRD_PARTY.md).
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
G="$GENC/bionic"; B="$BUILDC/bionic"
mkdir -p "$G" "$B"
tools/libc/build_bionic_aosp.sh "$B" "$TERCEROS/aosp"
echo '{"functions": []}' > "$G/functions.json"   # sin Ghidra: cada función de esta biblioteca tiene su FDE
"$BUILD/relocdump" "$B/libbionic.so" > "$G/relocs.tsv"
python3 -I tools/py/reconcile.py "$B/libbionic.so" "$G/functions.json" "$G/relocs.tsv" "$G/entries.json" | tail -1
python3 -I tools/py/export_tsv.py "$G"
"$BUILD/recomp" --ns=bionic "$B/libbionic.so" "$G" coverage | tail -1
"$BUILD/recomp" --ns=bionic "$B/libbionic.so" "$G" emit bionic ALL | tail -2
