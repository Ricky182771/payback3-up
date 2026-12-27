#!/usr/bin/env bash
# dependencias.sh — en Linux: baja llvm-mingw y las bibliotecas de terceros, con su sha256 fijado, y las compila para Windows como
# bibliotecas ESTÁTICAS en third_party/win/install. Así los .exe del port no necesitan ninguna DLL que no traiga Windows.
# Lo que ya está compilado no se repite. Después: scripts/windows/compilar.sh. Licencias: THIRD_PARTY.md.
set -euo pipefail
cd "$(dirname "$0")/../.."
source scripts/env.sh
W="$TERCEROS/win" D="$TERCEROS/win/descargas" I="$TERCEROS/win/install"
J=${PB3_TRABAJOS:-3}
mkdir -p "$D" "$I/licencias"
export PB3_MINGW="${PB3_MINGW:-$TERCEROS/win/llvm-mingw}"
GH=https://github.com

baja() {   # baja FICHERO SHA256 URL
  if ! echo "$2  $D/$1" | sha256sum -c --status 2>/dev/null; then
    curl -fsSL --retry 3 "$3" -o "$D/$1.tmp"; echo "$2  $D/$1.tmp" | sha256sum -c --quiet; mv "$D/$1.tmp" "$D/$1"
  fi
}
MINGW_VER=20261215
if [ ! -x "$PB3_MINGW/bin/x86_64-w64-mingw32-clang++" ]; then
  baja llvm-mingw-linux.tar.xz 7f4e94c4c3a22644d55d161c15c3c0cb4aae2373a83af87e460bb8c0af7058be $GH/mstorsjo/llvm-mingw/releases/download/$MINGW_VER/llvm-mingw-$MINGW_VER-ucrt-ubuntu-22.04-x86_64.tar.xz
  rm -rf "$W/m.tmp"; mkdir "$W/m.tmp"; tar -xf "$D/llvm-mingw-linux.tar.xz" -C "$W/m.tmp" --strip-components=1; mv "$W/m.tmp" "$PB3_MINGW"
fi

C="$W/compilar"; mkdir -p "$C"
fuente() {   # fuente NOMBRE FICHERO SHA256 URL LICENCIA: la descomprime en $C/NOMBRE y guarda su licencia
  baja "$2" "$3" "$4"
  rm -rf "${C:?}/$1"; mkdir "$C/$1"; tar -xf "$D/$2" -C "$C/$1" --strip-components=1
  cp "$C/$1/$5" "$I/licencias/$1.txt"
}
listo() { [ -e "$I/.$1" ] && echo "$1: ya está"; }
cmk() {   # cmk NOMBRE [SUBCARPETA] -- OPCIONES
  local n=$1 s=$1; shift
  [ "$1" = -- ] || { s="$n/$1"; shift; }; shift
  cmake -S "$C/$s" -B "$C/$n-b" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/scripts/windows/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$I" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_PREFIX_PATH="$I" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON "$@" > "$C/$n.log" 2>&1 \
    && ninja -C "$C/$n-b" -j"$J" install >> "$C/$n.log" 2>&1 || { tail -60 "$C/$n.log" >&2; echo "$n: no compiló" >&2; exit 1; }
  rm -rf "$C/$n-b" "${C:?}/$n"; touch "$I/.$n"; echo "$n: listo"
}

listo zlib || { fuente zlib zlib-1.3.1.tar.gz 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 $GH/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz LICENSE
  cmk zlib -- -DZLIB_BUILD_EXAMPLES=OFF
  rm -f "$I"/bin/*zlib*.dll "$I"/lib/libzlib.dll.a; mv "$I/lib/libzlibstatic.a" "$I/lib/libz.a"; }   # zlib 1.3.1 compila siempre las dos
listo libpng || { fuente libpng libpng-1.6.50.tar.gz 71158e53cfdf2877bc99bcab33641d78df3f48e6e0daad030afe9cb8c031aa46 $GH/pnggroup/libpng/archive/refs/tags/v1.6.50.tar.gz LICENSE
  cmk libpng -- -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DZLIB_ROOT="$I" -DZLIB_USE_STATIC_LIBS=ON; }
listo zstd || { fuente zstd zstd-1.5.7.tar.gz eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3 $GH/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz LICENSE
  cmk zstd build/cmake -- -DZSTD_BUILD_SHARED=OFF -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_PROGRAMS=OFF -DZSTD_BUILD_TESTS=OFF; }
listo capstone || { fuente capstone capstone-5.0.3.tar.gz 3970c63ca1f8755f2c8e69b41432b710ff634f1b45ee4e5351defec4ec8e1753 $GH/capstone-engine/capstone/archive/refs/tags/5.0.3.tar.gz LICENSE.TXT
  cmk capstone -- -DCAPSTONE_ARCHITECTURE_DEFAULT=OFF -DCAPSTONE_ARM64_SUPPORT=ON -DCAPSTONE_BUILD_TESTS=OFF -DCAPSTONE_BUILD_CSTOOL=OFF -DCAPSTONE_INSTALL=ON; }
listo opus || { fuente opus opus-1.5.2.tar.gz 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1 $GH/xiph/opus/releases/download/v1.5.2/opus-1.5.2.tar.gz COPYING
  cmk opus -- -DOPUS_BUILD_PROGRAMS=OFF -DOPUS_BUILD_TESTING=OFF -DOPUS_STACK_PROTECTOR=OFF -DOPUS_FORTIFY_SOURCE=OFF; }
listo libogg || { fuente libogg libogg-1.3.5.tar.gz 0eb4b4b9420a0f51db142ba3f9c64b333f826532dc0f48c6410ae51f4799b664 $GH/xiph/ogg/releases/download/v1.3.5/libogg-1.3.5.tar.gz COPYING
  cmk libogg -- -DBUILD_TESTING=OFF -DINSTALL_DOCS=OFF; }
listo libvorbis || { fuente libvorbis libvorbis-1.3.7.tar.gz 0e982409a9c3fc82ee06e08205b1355e5c6aa4c36bca58146ef399621b0ce5ab $GH/xiph/vorbis/releases/download/v1.3.7/libvorbis-1.3.7.tar.gz COPYING
  cmk libvorbis -- ; }
listo opusfile || { fuente opusfile opusfile-0.12.tar.gz 118d8601c12dd6a44f52423e68ca9083cc9f2bfe72da7a8c1acb22a80ae3550b $GH/xiph/opusfile/releases/download/v0.12/opusfile-0.12.tar.gz COPYING
  for f in info internal opusfile stream; do   # sin http: no se conecta a nada
    "$PB3_MINGW/bin/x86_64-w64-mingw32-clang" -O2 -w -I"$C/opusfile/include" -I"$I/include" -I"$I/include/opus" -c "$C/opusfile/src/$f.c" -o "$C/opusfile/$f.o"
  done
  "$PB3_MINGW/bin/llvm-ar" rcs "$I/lib/libopusfile.a" "$C"/opusfile/*.o; cp "$C/opusfile/include/opusfile.h" "$I/include/"
  rm -rf "$C/opusfile"; touch "$I/.opusfile"; echo "opusfile: listo"; }
listo utfcpp || { fuente utfcpp utfcpp-4.0.6.tar.gz 6920a6a5d6a04b9a89b2a89af7132f8acefd46e0c2a7b190350539e9213816c0 $GH/nemtrif/utfcpp/archive/refs/tags/v4.0.6.tar.gz LICENSE
  cmk utfcpp -- ; }   # cabeceras que usa TagLib
listo taglib || { fuente taglib taglib-2.3.2.tar.gz 3ca2d8afaa7f1cf7f6ed10e511ebc368bfacd6dcaa3dbfa690b89e502e8963dc $GH/taglib/taglib/releases/download/v2.3.2/taglib-2.3.2.tar.gz COPYING.LGPL
  cp "$C/taglib/COPYING.MPL" "$I/licencias/taglib-MPL.txt"
  cmk taglib -- -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DBUILD_BINDINGS=OFF -DZLIB_ROOT="$I" -DZLIB_USE_STATIC_LIBS=ON; }
listo SDL3 || { fuente SDL3 SDL3-3.4.22.tar.gz 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427 $GH/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz LICENSE.txt
  cmk SDL3 -- -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_TEST_LIBRARY=OFF; }

# Cabeceras de Vulkan: el cargador (vulkan-1.dll) lo pone el controlador de la GPU.
if ! listo vulkan; then
  fuente Vulkan-Headers Vulkan-Headers-1.4.371.tar.gz 8f420e53af977e012041f73eb30015bdde48445bfa5661a640ba2e977d091c20 $GH/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.371.tar.gz LICENSE.md
  fuente Vulkan-Utility Vulkan-Utility-Libraries-1.4.370.0.tar.gz 41af4da957498ec60097b0a06c3cb24472dad1caa2f04e0a3c3ab3b9713e02b6 $GH/KhronosGroup/Vulkan-Utility-Libraries/archive/refs/tags/vulkan-sdk-1.4.370.0.tar.gz LICENSE.md
  rm -rf "$W/Vulkan-Headers" "$W/vulkan-utility"; mkdir -p "$W/Vulkan-Headers" "$W/vulkan-utility"
  cp -r "$C/Vulkan-Headers/include" "$W/Vulkan-Headers/"; cp -r "$C/Vulkan-Utility/include" "$W/vulkan-utility/"
  rm -rf "$C/Vulkan-Headers" "$C/Vulkan-Utility"; touch "$I/.vulkan"; echo "vulkan: listo"
fi
