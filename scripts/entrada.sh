#!/usr/bin/env bash
# entrada.sh SALIDA INFORME — M7: juega scripts/guiones/entrada.txt y comprueba que cada tecla hizo lo suyo: el modo y el arma
# de cada "hud", y los modos de ventana. Sirve para cualquier versión con target.
set -euo pipefail
cd "$(dirname "$0")/.."
O=$1 R=$2
scripts/m4_run.sh "$O" 400 PB3_INPUT_PLAY="$PWD/scripts/guiones/entrada.txt" PB3_NOTRACE=1 PB3_SHOT_EVERY=100000 PB3_PRESENT=mailbox >/dev/null
if grep ERROR "$O/stderr.txt"; then exit 1; fi
V=$(awk '/guion\] hud modo:/{m=$0; sub(/.*modo: /,"",m); sub(/,.*/,"",m); getline; print m, $2}' "$O/stderr.txt" | paste -sd'|')
W=$(grep -o 'ventana: modo .*' "$O/stderr.txt" | sed 's/.* //' | paste -sd'|')
{ echo "modo y arma (aeronave, pasajero, a pie, cuchillo, pistola): $V"; echo "modos de ventana: $W"; } | tee "$R"
[ "$V" = "aeronave 13|a pie 13|a pie 13|a pie 0|a pie 13" ]
[ "$W" = "completa|sin_bordes|ventana" ]
test -s "$O/foto_ventana.png"
echo "entrada: correcta" | tee -a "$R"
