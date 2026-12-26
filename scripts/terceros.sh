#!/usr/bin/env bash
# terceros.sh [--todo] — baja en $TERCEROS (third_party/) el código de terceros, en las versiones probadas: la conversión ASTC -> BC7 y
# bionic de AOSP y los decodificadores dr_libs. De cada repo, solo las carpetas que se usan. Lo que ya está no se toca. Licencias: THIRD_PARTY.md. Es lo único que usa la red.
#   sin opciones: lo que compila scripts/build.sh.
#   --todo: además, lo del banco de codificadores (bench_bc7), astcenc para la prueba de ASTC en Vulkan (reproduce.sh, paso 10) y
#           block_compression, para rehacer los .spv de tools/bc7/gpu (están en el repo; hace falta naga: cargo install naga-cli --version 31.0.1).
#           Se puede pedir después: solo baja lo que falta.
set -euo pipefail
case "${1:-}" in '') TODO=;; --todo) TODO=1;; *) echo "opción desconocida: $1 (uso: scripts/terceros.sh [--todo])"; exit 2;; esac
cd "$(dirname "$0")/.."
source scripts/env.sh
D=$TERCEROS; mkdir -p "$D"
# Git en MSYS (Git Bash): rutas -C de Windows y sin convertir los patrones de sparse-checkout
# (/libm/ -> C:/Program Files/Git/libm/). Fuera de MSYS usa git tal cual.
if command -v cygpath >/dev/null 2>&1; then
  gitw() { MSYS_NO_PATHCONV=1 git -C "$(cygpath -w "$1")" "${@:2}"; }
else
  gitw() { git -C "$1" "${@:2}"; }
fi
T=$(mktemp -d "$D/bajando.XXXXXX"); trap 'rm -rf "${T:?}"' EXIT   # se baja aquí y se mueve entero: un corte no deja nada a medias
pon() { mkdir -p "$(dirname "$D/$2")"; mv "$1" "$D/$2"; echo "$2: bajado"; }
repo() {   # repo DIR URL COMMIT RUTA...: de ese commit, solo esas rutas (patrones de sparse-checkout)
  local d="$D/$1"
  if [ ! -d "$d" ]; then
    git init -q "$T/repo"; gitw "$T/repo" remote add origin "$2"; gitw "$T/repo" sparse-checkout set --no-cone "${@:4}"
    gitw "$T/repo" fetch -q --depth 1 --filter=blob:none origin "$3"; gitw "$T/repo" checkout -q FETCH_HEAD
    pon "$T/repo" "$1"
  elif [ "$(gitw "$d" rev-parse HEAD)" != "$3" ]; then echo "$1: AVISO, no es el commit probado ($3)"
  elif [ "$(gitw "$d" config core.sparseCheckout)" = true ] && printf '%s\n' "${@:4}" | grep -qvxFf <(gitw "$d" sparse-checkout list); then
    rm -f "$d"/.git/{index,info/sparse-checkout}.lock   # los deja un corte a la fuerza (kill -9, apagón) y no dejarían repetir
    gitw "$d" sparse-checkout add "${@:4}"; echo "$1: ampliado"   # git apunta las rutas al final: si se corta, se repite
  else echo "$1: ya está"; fi
}
tar_de() {   # tar_de DIR_FINAL URL SHA256 [RUTA_DENTRO...]: todo o solo esas rutas
  [ ! -d "$D/$1" ] || { echo "$1: ya está"; return; }
  curl -fsSL "$2" -o "$T/paquete"; echo "$3  $T/paquete" | sha256sum -c --quiet
  tar -xf "$T/paquete" -C "$T" "${@:4}"; pon "$T/$(basename "$1")" "$1"
}
GH=https://github.com AOSP=https://android.googlesource.com/platform
repo bc7/basis_universal $GH/BinomialLLC/basis_universal c9891ef68870d5e9e46b4ba73a9d7be960e2a019 \
  /LICENSE /NOTICE /transcoder/ /zstd/zstd.h /zstd/zstd_errors.h ${TODO:+"/encoder/basisu_bc7e_scalar.*"}
repo astc-encoder $GH/ARM-software/astc-encoder 506714d329c53eeb0904fa1cfb41910e184f4a99 /LICENSE.txt "/Source/astcenc*" ${TODO:+/CMakeLists.txt /Source/}
repo dr_libs $GH/mackron/dr_libs dfbebc36e7a17a0f9511798c1bd77d96f0e74413 /LICENSE /dr_mp3.h /dr_flac.h /dr_wav.h
# libbionic desde el código fuente de AOSP (tools/libc/build_bionic_aosp.sh), en lugar de la libm.a/libc.a del NDK.
repo aosp/bionic $AOSP/bionic a63b21091ada240d92f8ceadb1cabbdedaaab81b /libm/ \
  /libc/{async_safe/include,bionic,include,kernel/android/uapi,kernel/uapi/{asm-arm64,asm-generic,linux},private,stdio,upstream-netbsd,upstream-openbsd}/   # ndk-r29
repo aosp/arm-optimized-routines $AOSP/external/arm-optimized-routines d7c644304e83c9bb92ede58c9c204d55f8157817 /LICENSE "/math/*.[ch]" /math/include/
repo aosp/llvm-libc $AOSP/external/llvm-libc efa01529d88ebf15ea262e4c47fe28f07fd0cb23 \
  /LICENSE /hdr/ /include/ /src/stdlib/ /src/__support/{common.h,CPP/,macros/}
tar_de aosp/compiler-rt-21.1.8.src $GH/llvm/llvm-project/releases/download/llvmorg-21.1.8/compiler-rt-21.1.8.src.tar.xz dd54ae21aee1780fac59445b51ebff601ad016b31ac3a7de3b21126fd3ccb229 \
  compiler-rt-21.1.8.src/{LICENSE.TXT,lib/builtins}
[ -n "$TODO" ] || exit 0
tar_de bc7/block_compression/block_compression-0.3.0 https://static.crates.io/crates/block_compression/block_compression-0.3.0.crate 59cb1b21dd2fe18c47d224c2e4f1f26a0852c84ffd2c8978cf94c33fb6dd3fc4
repo bc7/bc7enc_rdo $GH/richgel999/bc7enc_rdo b9438627eef73a1157e84201b6fa6eb2ffd6d9f0 /LICENSE "/bc7decomp.*" /bc7e.ispc
repo bc7/ISPCTextureCompressor $GH/GameTechDev/ISPCTextureCompressor 79ddbc90334fc31edd438e68ccb0fe99b4e15aab /license.txt /ispc_texcomp/
