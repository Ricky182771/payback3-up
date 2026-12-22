#!/usr/bin/env bash
# ghidra.sh FUNCTIONS.json — importa y analiza el .so de $TARGET si no lo está ya y exporta sus funciones (unos 15 min y 3 GB).
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
: "${GHIDRA_HOME:?pon en GHIDRA_HOME la carpeta de Ghidra 12.1.4}"
H="$GHIDRA_HOME/support/analyzeHeadless"
if [ ! -d "$GHIDRA_PROJ_DIR/$GHIDRA_PROJ_NAME.rep" ]; then
  # En otra carpeta hasta que acabe: un análisis cortado no puede pasar por bueno.
  T="$GHIDRA_PROJ_DIR.tmp"; rm -rf "$T"; mkdir -p "$T"
  "$H" "$T" "$GHIDRA_PROJ_NAME" -import "$GAME_SO" -overwrite -scriptPath tools/ghidra -postScript PB3Analyze.java "$T/analisis.txt" \
    -analysisTimeoutPerFile 3000 -max-cpu 6 > "$T/ghidra.log" 2>&1 || { tail -20 "$T/ghidra.log"; exit 1; }
  rm -rf "$GHIDRA_PROJ_DIR"; mv "$T" "$GHIDRA_PROJ_DIR"
fi
"$H" "$GHIDRA_PROJ_DIR" "$GHIDRA_PROJ_NAME" -process libpayback3.so -noanalysis -readOnly \
  -scriptPath tools/ghidra -postScript ExportFunctions.java "$1.tmp" > "$GEN/ghidra_export.log" 2>&1 || { tail -20 "$GEN/ghidra_export.log"; exit 1; }
mv "$1.tmp" "$1"
