#!/usr/bin/env bash
# oracle_build.sh [SALIDA] — compila el oráculo nativo del teléfono (M3, tarea 2) con el NDK:
# tools/oracle (cargador + trampolines) + las MISMAS fuentes compartidas que el PC
# (runtime/android/*, trace.cpp, format.cpp). Necesita $GEN/target.hpp y $GEN/m3/java_target.inc.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
: "${NDK:?pon en NDK la carpeta del Android NDK r30}"
CXX="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang++"
OUT="${1:-$BUILD/m3/phone/pb3_oracle}"
mkdir -p "$(dirname "$OUT")"
# El NDK no trae vk_enum_string_helper.h (nombres de las constantes en el registro): se usan las
# cabeceras de Khronos del sistema, enlazadas solas para no mezclar el resto de /usr/include.
VKI="$BUILDC/vk_headers"; mkdir -p "$VKI"
ln -sfn /usr/include/vulkan "$VKI/vulkan"; ln -sfn /usr/include/vk_video "$VKI/vk_video"
"$CXX" -std=c++20 -O2 -g0 -fno-strict-aliasing -Wall -Wno-unused-function -static-libstdc++ \
  -I"$VKI" -Iruntime -Itools/common -I"$GEN" -I"$GEN/m3" \
  tools/oracle/oracle.cpp tools/oracle/tramp.S runtime/trace.cpp runtime/format.cpp \
  runtime/android/jni.cpp runtime/android/looper.cpp runtime/android/android.cpp runtime/android/vulkan.cpp \
  runtime/android/opensl.cpp runtime/android/driver.cpp \
  -llog -ldl -lm -lmediandk -landroid -o "$OUT"
echo "oráculo: $OUT ($(stat -c %s "$OUT") bytes)"
