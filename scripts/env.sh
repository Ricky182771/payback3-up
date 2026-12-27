# env.sh — rutas comunes. Se carga con `source scripts/env.sh` desde la raíz del repo.
# TARGET: la versión del juego (targets/<versión>.toml). Cada una tiene lo suyo aparte: generated/<versión>/, build-<versión>/ y
# $ANALYSIS/<versión>/ (ext: los APK extraídos; jadx; ghidra; decomp). Lo que no depende de ella va a generated/comun/ y build-comun/.
export TARGET="${TARGET:-3.0.6}"
export RECOMP_ROOT="${RECOMP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
export ANALYSIS="${ANALYSIS:-$RECOMP_ROOT/analysis}"        # análisis del juego y evidencia de las pruebas (no va a git)
export TERCEROS="${TERCEROS:-$RECOMP_ROOT/third_party}"     # fuentes de terceros (scripts/terceros.sh; no van a git)
export APKS="${APKS:-$HOME/payback3-apk}"                   # los APK de tu copia del juego
# Siempre a partir de TARGET, aunque ya estén en el entorno: un script puede llamar a otro con otra versión.
export GAME_SO="$ANALYSIS/$TARGET/ext/split_config.arm64_v8a/lib/arm64-v8a/libpayback3.so"
export ASSETS="$ANALYSIS/$TARGET/ext/base/assets"
export DECOMP="$ANALYSIS/$TARGET/decomp"   # assets descomprimidos con liblzma, para los tests
# Solo para migrar a otra versión del juego o para reproduce.sh, no para compilar el port: GHIDRA_HOME (Ghidra 12.1.4, con JDK 21),
# NDK (Android NDK r30) y PHONE_SERIAL (el teléfono de las comparaciones, el de "adb devices").
export GHIDRA_HOME="${GHIDRA_HOME:-}" NDK="${NDK:-}" PHONE_SERIAL="${PHONE_SERIAL:-}"
export GHIDRA_PROJ_DIR="$ANALYSIS/$TARGET/ghidra" GHIDRA_PROJ_NAME=pb3
export GEN="$RECOMP_ROOT/generated/$TARGET" GENC="$RECOMP_ROOT/generated/comun"
export BUILD="${PB3_BUILD:-$RECOMP_ROOT/build-$TARGET}" BUILDC="$RECOMP_ROOT/build-comun"
export BIONIC_SO="$BUILDC/bionic/libbionic.so"
# construye OBJETIVO...: ninja en $BUILD con 3 trabajos. Si va bien, solo la última línea; si falla, el error del compilador.
construye() {
  local s
  if s=$(ninja -C "$BUILD" -j3 "$@" 2>&1); then tail -1 <<< "$s"; return; fi
  grep -vE '^\[[0-9]+/[0-9]+\] (Building|Linking)' <<< "$s" | head -60 >&2
  echo "No compiló. Si falta una cabecera o una biblioteca, revisa los paquetes de README.md, \"Requirements\"." >&2
  return 1
}
