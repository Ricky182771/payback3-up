#!/usr/bin/env bash
# oracle_run.sh PC_RUN SALIDA [plazo_s=60] [extra_env] — M3 tarea 2: ejecuta pb3_oracle (el .so
# ORIGINAL, nativo) en el teléfono con las mismas entradas que la ejecución PC_RUN de pb3_m3 y
# trae sus trazas a SALIDA.
#
# Sube a /data/local/tmp/pb3m3/ o a PHONE_DIR (lo único que se toca del teléfono): pb3_oracle, libpayback3.so,
# vk_host.txt y solo los assets que abrió el PC (AAssetManager_open en sus trazas). No borra el
# directorio: lo hace reproduce.sh al terminar (o `adb shell rm -rf /data/local/tmp/pb3m3`).
# La ruta interna del teléfono se rellena para medir lo mismo que la del PC
# ($PCD): así snprintf devuelve las mismas longitudes en las dos bandas.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
PC_RUN=$1 OUT=$2 T=${3:-60} EXTRA=${4:-}   # EXTRA: "VAR=valor [taskset MÁSCARA]" delante de pb3_oracle
export ANDROID_SERIAL="${PHONE_SERIAL:?pon en PHONE_SERIAL el teléfono, como sale en adb devices}"
P=${PHONE_DIR:-/data/local/tmp/pb3m3}   # M4: PHONE_DIR=/data/local/tmp/pb3m4 VK_REAL=1 (sin vk_host.txt)
VKH="PB3_VK_HOST=$P/vk_host.txt"; [ -z "${VK_REAL:-}" ] || VKH=
PCD="${PB3_DATA:-$HOME/.local/share/payback3-pruebas-m3}"
pad=$(( ${#PCD} - ${#P} - 1 - 9 ))
[ $pad -ge 1 ] || { echo "oracle_run: la ruta del PC ($PCD) es demasiado corta para igualarla" >&2; exit 1; }
D="$P/$(printf 'd%.0s' $(seq $pad))/payback3"

scripts/oracle_build.sh >/dev/null   # siempre: los fakes y la traza se comparten con el PC
adb shell mkdir -p $P/assets
adb push "$BUILD/m3/phone/pb3_oracle" "$BUILD/m3/vk_host.txt" $P/ >/dev/null
adb shell "[ -f $P/libpayback3.so ]" || adb push "$GAME_SO" $P/libpayback3.so >/dev/null
grep -oh 'AAssetManager_open(obj:AAssetManager, "[^"]*"' "$PC_RUN"/T*.txt | sed 's/.*, "//; s/"$//' | sort -u |
while read -r a; do
  adb shell -n mkdir -p "$P/assets/$(dirname "$a")"   # -n: si no, adb se come el resto de la lista
  adb push "$ASSETS/$a" "$P/assets/$a" >/dev/null </dev/null
done
adb shell "cd $P && rm -rf $(dirname "$D") out && mkdir -p $D $D-ext out && $VKH $EXTRA ./pb3_oracle $P/libpayback3.so $P/assets $P/out $D $D-ext $D-obb $T > out/stdout.txt 2> out/stderr.txt; echo exit=\$?"
rm -rf "$OUT"; adb pull $P/out "$OUT" >/dev/null
grep -E '^\[driver\]|^oráculo' "$OUT/stderr.txt" || true
