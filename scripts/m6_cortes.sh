#!/usr/bin/env bash
# m6_cortes.sh DIR — caché BC7 a prueba de cortes (M6): mata pb3_cache --preparar con SIGKILL una y otra vez en momentos
# distintos; tras cada corte no puede haber ninguna entrada dañada y la vez siguiente tiene que seguir por donde iba.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
D=$1; rm -rf "$D"; mkdir -p "$D"
C="$BUILD/pb3_cache"; A="$ASSETS/Data/Additional"
cuenta() { find "$D" -name '*.bc7' | wc -l; }
tmps() { find "$D" -name '*.tmp.*' | wc -l; }
cortes=0 con_tmp=0 antes=0
for i in $(seq 1 80); do
  "$C" --preparar "$GAME_SO" "$A" --hilos "${PB3_TRABAJOS:-3}" --cache "$D" > "$D/salida.txt" 2>&1 & P=$!
  # El plazo máximo crece 0,1 s por intento: una textura de 16 Mtexels tarda más de 1 s y con cortes más seguidos nunca acabaría.
  # En los intentos impares el corte cae a propósito en plena escritura: espera a ver un temporal en el disco.
  if [ $((i % 2)) = 1 ]; then until compgen -G "$D/*/*.tmp.$P.*" >/dev/null || ! kill -0 $P 2>/dev/null; do sleep 0.01; done
  else ms=$((RANDOM % (800 + i * 100) + 150)); sleep "$((ms / 1000)).$(printf %03d $((ms % 1000)))"; fi
  if kill -9 $P 2>/dev/null; then cortes=$((cortes + 1)); fi
  r=0; wait $P 2>/dev/null || r=$?
  t=$(tmps); [ "$t" = 0 ] || con_tmp=$((con_tmp + 1))
  "$C" --comprobar --cache "$D" > "$D/comprobar.txt" || { cat "$D/comprobar.txt"; echo "FALLA: entradas dañadas tras el corte $i"; exit 1; }
  n=$(cuenta); [ "$n" -ge "$antes" ] || { echo "FALLA: se perdieron entradas ($antes -> $n)"; exit 1; }
  antes=$n
  [ $r -ne 0 ] || break
done
[ "$con_tmp" -gt 0 ] || { echo "FALLA: ningún corte cayó durante una escritura"; exit 1; }
[ $r -eq 0 ] || { echo "FALLA: no terminó en 80 intentos"; exit 1; }
"$C" --preparar "$GAME_SO" "$A" --hilos "${PB3_TRABAJOS:-3}" --cache "$D" | tail -1 | tee "$D/final.txt"
grep -q " 0 convertidas" "$D/final.txt" || { echo "FALLA: quedaban texturas por convertir"; exit 1; }
[ "$(tmps)" = 0 ] || { echo "FALLA: quedan temporales"; exit 1; }
echo "cortes con SIGKILL: $cortes ($con_tmp dejaron un fichero a medio escribir); entradas al final: $(cuenta), ninguna dañada"
