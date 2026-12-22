#!/usr/bin/env bash
# terceros.sh [--bancos] — baja en $TERCEROS (third_party/) el código de terceros, en las versiones probadas: la conversión ASTC -> BC7 y
# bionic de AOSP. Lo que ya está no se toca. Licencias: THIRD_PARTY.md. Es lo único que usa la red.
#   --bancos: además, lo que solo usa el banco de codificadores (bench_bc7).
# Los .spv de tools/bc7/gpu están en el repo; para rehacerlos hace falta naga: cargo install naga-cli --version 31.0.1.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
D=$TERCEROS; mkdir -p "$D"
T=$(mktemp -d "$D/bajando.XXXXXX"); trap 'rm -rf "${T:?}"' EXIT   # se baja aquí y se mueve entero: un corte no deja nada a medias
pon() { mkdir -p "$(dirname "$D/$2")"; mv "$1" "$D/$2"; echo "$2: bajado"; }
repo() {   # repo DIR URL COMMIT
  if [ -d "$D/$1" ]; then
    [ "$(git -C "$D/$1" rev-parse HEAD)" = "$3" ] && echo "$1: ya está" || echo "$1: AVISO, no es el commit probado ($3)"; return
  fi
  git init -q "$T/repo"; git -C "$T/repo" fetch -q --depth 1 "$2" "$3"; git -C "$T/repo" checkout -q FETCH_HEAD
  pon "$T/repo" "$1"
}
tar_de() {   # tar_de DIR_FINAL URL SHA256 [RUTA_DENTRO...]: todo o solo esas rutas
  [ ! -d "$D/$1" ] || { echo "$1: ya está"; return; }
  curl -fsSL "$2" -o "$T/paquete"; echo "$3  $T/paquete" | sha256sum -c --quiet
  tar -xf "$T/paquete" -C "$T" "${@:4}"; pon "$T/$(basename "$1")" "$1"
}
repo bc7/basis_universal https://github.com/BinomialLLC/basis_universal c9891ef68870d5e9e46b4ba73a9d7be960e2a019
repo astc-encoder https://github.com/ARM-software/astc-encoder 506714d329c53eeb0904fa1cfb41910e184f4a99
tar_de mesa-26.3.2 https://archive.mesa3d.org/mesa-26.3.2.tar.xz a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d \
  mesa-26.3.2/src/util mesa-26.3.2/src/compiler/glsl/astc_decoder.glsl
tar_de bc7/block_compression/block_compression-0.3.0 https://static.crates.io/crates/block_compression/block_compression-0.3.0.crate 59cb1b21dd2fe18c47d224c2e4f1f26a0852c84ffd2c8978cf94c33fb6dd3fc4
# libbionic desde el código fuente de AOSP (tools/libc/build_bionic_aosp.sh), en lugar de la libm.a/libc.a del NDK.
repo aosp/bionic https://android.googlesource.com/platform/bionic a63b21091ada240d92f8ceadb1cabbdedaaab81b   # ndk-r29
repo aosp/arm-optimized-routines https://android.googlesource.com/platform/external/arm-optimized-routines d7c644304e83c9bb92ede58c9c204d55f8157817
repo aosp/llvm-libc https://android.googlesource.com/platform/external/llvm-libc efa01529d88ebf15ea262e4c47fe28f07fd0cb23
tar_de aosp/compiler-rt-21.1.8.src https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/compiler-rt-21.1.8.src.tar.xz dd54ae21aee1780fac59445b51ebff601ad016b31ac3a7de3b21126fd3ccb229
[ "${1:-}" = --bancos ] || exit 0
repo bc7/bc7enc_rdo https://github.com/richgel999/bc7enc_rdo b9438627eef73a1157e84201b6fa6eb2ffd6d9f0
repo bc7/ISPCTextureCompressor https://github.com/GameTechDev/ISPCTextureCompressor 79ddbc90334fc31edd438e68ccb0fe99b4e15aab
