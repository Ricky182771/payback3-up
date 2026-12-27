#!/usr/bin/env bash
# compilar.sh — en Linux: compila el port para Windows x86-64 SIN nada del juego (como scripts/build.sh). Antes: scripts/terceros.sh y
# scripts/windows/dependencias.sh. Deja build-win-<versión>/. El juego lo recompila después cada usuario en su PC, con su APK.
set -euo pipefail
cd "$(dirname "$0")/../.."
export PB3_BUILD="$PWD/build-win-${TARGET:-3.0.6}"   # aparte de la compilación de Linux
source scripts/env.sh
W="$TERCEROS/win"
export PB3_MINGW="${PB3_MINGW:-$W/llvm-mingw}" QT_WIN="${QT_WIN:-$W/qt/6.10.2/llvm-mingw_64}" QT_HOST="${QT_HOST:-$W/qt/6.10.2/gcc_64}"
N="$BUILD/nativo"; mkdir -p "$N"
python3 -I tools/py/target.py cabeceras "targets/$TARGET.toml" "$GEN"

echo "== recompilador para este equipo (solo para generar libbionic)"
if [ ! -e "$N/capstone/lib/libcapstone.a" ]; then
  rm -rf "$N/cs"; mkdir "$N/cs"; tar -xf "$W/descargas/capstone-5.0.3.tar.gz" -C "$N/cs" --strip-components=1
  cmake -S "$N/cs" -B "$N/cs/b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCAPSTONE_ARCHITECTURE_DEFAULT=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCAPSTONE_ARM64_SUPPORT=ON -DCAPSTONE_BUILD_TESTS=OFF -DCAPSTONE_BUILD_CSTOOL=OFF -DCMAKE_INSTALL_PREFIX="$N/capstone" -DCMAKE_INSTALL_LIBDIR=lib > "$N/cs.log" 2>&1
  ninja -C "$N/cs/b" install >> "$N/cs.log" 2>&1 || { tail -40 "$N/cs.log"; exit 1; }
fi
CXXN="${CXX_NATIVO:-c++} -std=gnu++20 -O2 -Iruntime -Itools/common -I$N/capstone/include"
$CXXN tools/relocdump/relocdump.cpp -o "$BUILD/relocdump"
$CXXN tools/recomp/main.cpp tools/recomp/translate.cpp -o "$BUILD/recomp" "$N/capstone/lib/libcapstone.a"

echo "== libbionic (libm y parte de libc, de AOSP), recompilada a x86-64"
PATH="$PB3_MINGW/bin:$PATH" scripts/bionic.sh   # el mismo clang que compila el resto

echo "== port para Windows"
ICO="$BUILD/pb3.ico"
if [ ! -e "$ICO" ]; then
  for t in 16 32 48 64 256; do rsvg-convert -w $t -h $t tools/lanzador/payback3-up.svg -o "$BUILD/i$t.png"; done
  convert "$BUILD"/i{16,32,48,64,256}.png "$ICO"
fi
cmake -S . -B "$BUILD/port" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/scripts/windows/toolchain.cmake" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DTARGET="$TARGET" -DTERCEROS="$TERCEROS" -DPB3_ESTATICO=ON -DPB3_ICONO="$ICO" > "$BUILD/cmake.log" 2>&1 || { tail -40 "$BUILD/cmake.log"; exit 1; }
BUILD="$BUILD/port" construye recomp pb3_config pb3_m4 pb3_cache test_config test_bc7 test_photo

echo "== ventana (Qt)"
# QT_WIN y QT_HOST: Qt para llvm-mingw y el mismo Qt para este equipo (moc, rcc); scripts/windows/qt.sh los baja.
cmake -S tools/lanzador/qt -B "$BUILD/ventana" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/scripts/windows/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON -DCMAKE_PREFIX_PATH="$QT_WIN" -DVulkan_INCLUDE_DIR="$W/Vulkan-Headers/include" -DQT_HOST_PATH="$QT_HOST" -DPB3_ICONO="$ICO" > "$BUILD/qt.log" 2>&1 || { tail -40 "$BUILD/qt.log"; exit 1; }
BUILD="$BUILD/ventana" construye
