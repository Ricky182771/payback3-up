#!/usr/bin/env bash
# build.sh — compila el port sin nada del juego: ni el APK, ni Ghidra, ni el NDK. Antes: scripts/terceros.sh.
# Deja ./payback3-up, el lanzador, que recompila el juego con el APK del usuario la primera vez que se abre.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
python3 -I tools/py/target.py cabeceras "targets/$TARGET.toml" "$GEN"
configura() { cmake -S . -B "$BUILD" -G Ninja -DTARGET="$TARGET" -DTERCEROS="$TERCEROS" -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang >/dev/null; }
echo "== recompilador"; configura; ninja -C "$BUILD" -j3 relocdump recomp | tail -1
echo "== libbionic (libm y parte de libc, de AOSP), recompilada a x86-64"; scripts/bionic.sh
echo "== runtime y conversor de texturas"; configura   # otra vez: ahora existe el C++ de libbionic
SOLO_RAIZ=1 scripts/paquete.sh
ln -sfn "$(ls -d "$BUILD"/paquete/raiz/payback3-up-*)/usr/bin/payback3-up" payback3-up
[ ! -L payback3 ] || rm payback3   # el enlace de antes del cambio de nombre
echo "Listo. Ahora: ./payback3-up CARPETA_CON_TUS_APK"
