# Third-party code

What this project uses that was written by others, where it comes from and under which licence. "Downloaded" sources are fetched by
`scripts/terceros.sh` at the pinned version shown here and are not stored in this repository.

## Included in this repository

| Files | Origin | Licence |
|---|---|---|
| `tools/bc7/mesa/texcompress_astc_luts.cpp` and `.h` | `src/util/`, Mesa 26.3.2, unchanged. From `https://archive.mesa3d.org/mesa-26.3.2.tar.xz`, sha256 `a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d` | MIT (`tools/bc7/mesa/LICENSE`) |
| `tools/bc7/gpu/astc_decode.wgsl` and `.spv` | WGSL port of `src/compiler/glsl/astc_decoder.glsl` and tables from `src/util/texcompress_astc_luts.cpp`, Mesa 26.3.2 | MIT (notice 1) |
| `tools/bc7/gpu/bc7_encode.spv`; edited excerpts in `generar.py` | `block_compression` 0.3.0 (crates.io), itself a port of Intel's ISPC Texture Compressor | MIT (notice 2 and `tools/bc7/gpu/block_compression-LICENSE`) |
| `murmur3` in `tools/bc7/bc7cache.cpp` | MurmurHash3 by Austin Appleby | Public domain |
| `runtime/sigs.inc`, `runtime/jni_names.inc`, `runtime/android/vk_fields.inc` | Function and field names and argument types listed from the public Android NDK, JNI and Vulkan headers. Interface facts, no code | Upstream headers: Apache-2.0 and BSD |

The two `.spv` files are the only binaries in git. `tools/bc7/gpu/generar.py` rebuilds them with naga 31.0.1 and the `block_compression` source from `scripts/terceros.sh --todo`.

## Downloaded and compiled into the program

| Component | Version | Used for | Licence |
|---|---|---|---|
| [dr_libs](https://github.com/mackron/dr_libs) | `dfbebc36e7a17a0f9511798c1bd77d96f0e74413` | `dr_mp3`, `dr_flac` and `dr_wav` for the vehicle radio | MIT-0 (upstream also offers public domain) |
| [bionic](https://android.googlesource.com/platform/bionic) | `a63b21091ada` (ndk-r29) | libbionic (below) | BSD-2-Clause, BSD-3-Clause, ISC, MIT, SunPro, Gay/Lucent, Apache-2.0, public domain |
| [arm-optimized-routines](https://android.googlesource.com/platform/external/arm-optimized-routines) | `d7c644304e83` | libbionic | MIT OR Apache-2.0 WITH LLVM-exception (used under MIT) |
| [llvm-libc](https://android.googlesource.com/platform/external/llvm-libc) | `efa01529d88e` | libbionic (`qsort`) | Apache-2.0 WITH LLVM-exception |
| [compiler-rt](https://github.com/llvm/llvm-project) | 21.1.8 | libbionic (128-bit `long double`) | Apache-2.0 WITH LLVM-exception; two files MIT OR NCSA |
| [Basis Universal](https://github.com/BinomialLLC/basis_universal) | `c9891ef68870` | BC7 encoder on the CPU | Apache-2.0, with NOTICE |
| [astc-encoder](https://github.com/ARM-software/astc-encoder) | `506714d329c5` | ASTC decoder on the CPU | Apache-2.0 |

Only the folders that are compiled, and the licences, are downloaded. Measured in December 2026, in MiB, before dr_libs was added (another 1.4 on disk). Network traffic includes git and TLS overhead; disk is what `du` reports:

| Component | Network | Disk | Folders |
|---|---|---|---|
| bionic | 2.6 | 14.0 | `libm`, parts of `libc` |
| arm-optimized-routines | 0.3 | 0.6 | `math`, without subfolders except `include` |
| llvm-libc | 0.4 | 3.1 | `hdr`, `include`, `src/stdlib`, parts of `src/__support` |
| compiler-rt | 2.5 | 2.2 | `lib/builtins` (the whole archive is downloaded) |
| Basis Universal | 0.9 | 5.2 | `transcoder`, two zstd headers |
| astc-encoder | 0.4 | 2.4 | `Source/astcenc*` |
| **Total** | **7.1** | **27.5** | |

`scripts/terceros.sh --todo` adds 0.7 MiB (4.9 on disk) that the normal build does not use:

| Component | Version | Used for | Licence |
|---|---|---|---|
| [bc7enc_rdo](https://github.com/richgel999/bc7enc_rdo) | `b9438627eef7` | encoder benchmark (`bench_bc7`) | MIT or public domain |
| [ISPCTextureCompressor](https://github.com/GameTechDev/ISPCTextureCompressor) | `79ddbc90334f` | encoder benchmark | MIT |
| [block_compression](https://crates.io/crates/block_compression) | 0.3.0 | rebuilding `bc7_encode.spv` | MIT |
| Basis Universal, `encoder/basisu_bc7e_scalar.*` | as above | encoder benchmark | Apache-2.0 |
| astc-encoder, the rest of `Source` | as above | `astcenc`, for the Vulkan ASTC test in `scripts/reproduce.sh` | Apache-2.0; `ThirdParty` has its own notices |

### libbionic in detail

The game was built against Android's C library, whose results differ from glibc's (`docs/TECHNICAL.md`, section 4). `tools/libc/build_bionic_aosp.sh` compiles 277
objects from the sources above into an AArch64 `libbionic.so`, which `scripts/bionic.sh` then recompiles to x86-64.

- **It is not derived from the NDK binaries.** An early version linked `libm.a` and `libc.a` from the Android NDK, whose SDK licence agreement restricts
  redistribution. That was dropped: everything now comes from AOSP source, with the system clang and bionic's own headers.
- Neither the sources nor the result are in this repository. A binary package does contain both the AArch64 library and its x86-64 translation, so it
  has to carry the notices. `scripts/paquete.sh` collects them from the downloaded sources into `usr/share/licenses/payback3-up/`.
- Licences found by reading the header of each compiled file:

| Part | Files | Licence |
|---|---|---|
| libm, FreeBSD msun and NetBSD complex | most of `bionic/libm` | SunPro, BSD-2-Clause, BSD-3-Clause, ISC, MIT; `w_cabs*.c` and `w_drem*.c` public domain |
| libm, Android glue | `fake_long_double.c`, `builtins.cpp` | Apache-2.0 |
| libc, gdtoa (via OpenBSD) | `strtod`, `gdtoa` helpers | David M. Gay / Lucent permissive notice |
| libc, NetBSD and Android | `rand_r`, `random`, `strtol`, `parsefloat`, `strtold`, `wcstod`, `fpclassify`, `rand` | BSD-3-Clause, BSD-2-Clause, Apache-2.0 (`rand.cpp`) |
| arm-optimized-routines, llvm-libc, compiler-rt | 24 + 1 + 29 files | as in the table above |

No file is under the GPL or has an advertising clause. Five msun files carry no notice of their own (four 6-line wrappers and `s_signgam.c`); they belong to msun and are covered by its licence.

## System libraries and tools (on Linux installed with dnf, not redistributed)

| Package | Used by | Licence |
|---|---|---|
| SDL3 | the game window, input and audio | Zlib |
| Vulkan loader, headers and utility libraries (headers only) | graphics | Apache-2.0 |
| Capstone | the recompiler | BSD-3-Clause (parts under other permissive licences) |
| zstd | required by the Basis Universal library | BSD-3-Clause OR GPL-2.0-only |
| libpng | debug screenshots | libpng |
| Opus | a decoder test and Opus playback through opusfile | BSD-3-Clause |
| [libvorbis](https://xiph.org/vorbis/) 1.3.7 | Ogg Vorbis playback through vorbisfile | BSD-3-Clause |
| [opusfile](https://opus-codec.org/) 0.12 | Ogg Opus playback | BSD-3-Clause |
| [TagLib](https://taglib.org/) 2.3.2 | artist, title and MP3 frame headers | LGPL-2.1-only OR MPL-1.1 |
| libstdc++, glibc | everything | GPL-3.0 with the GCC runtime exception; LGPL-2.1-or-later |
| clang, lld | building, and recompiling the game on the user's machine | Apache-2.0 WITH LLVM-exception |
| Python 3 | terminal launcher and engine | PSF |
| [Qt Base](https://www.qt.io/) 6.4 or later | optional graphical launcher | LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only |

### Windows

The Windows package contains everything it needs, so it redistributes the components below, plus SDL3 3.4.22, Capstone 5.0.3, zstd 1.5.7, libpng 1.6.50,
Opus 1.5.2, libvorbis 1.3.7, opusfile 0.12 and TagLib 2.3.2 from the table above. `scripts/windows/dependencias.sh`, `qt.sh` and `paquete.sh` download them at these
versions. Their notices are in the `licencias` folder of the package. None of them is in this repository.

| Component | Version | Used by | Licence |
|---|---|---|---|
| [zlib](https://zlib.net/) | 1.3.1 | libpng and TagLib | Zlib |
| [libogg](https://xiph.org/ogg/) | 1.3.5 | libvorbis and opusfile | BSD-3-Clause |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) and [Vulkan-Utility-Libraries](https://github.com/KhronosGroup/Vulkan-Utility-Libraries) | 1.4.371 and `vulkan-sdk-1.4.370.0` | headers only | Apache-2.0 (Vulkan-Headers also has parts under MIT) |
| [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) | 20261215 | the compiler (also included, reduced to what the launcher uses), and the mingw-w64 runtime linked into the program | Apache-2.0 WITH LLVM-exception; mingw-w64 has its own permissive notices |
| [Qt Base](https://download.qt.io/official_releases/qt/6.10/6.10.2/submodules/) | 6.10.2 | the window: four unmodified DLLs from the Qt servers | LGPL-3.0-only |
| [CPython](https://www.python.org/downloads/release/python-31317/) embeddable package | 3.13.17 | the launcher's engine | PSF, with the notices of the libraries it includes |
| [UTF8-CPP](https://github.com/nemtrif/utfcpp) | 4.0.6 | TagLib | BSL-1.0 |

Except for Qt, Python and the compiler, everything is linked statically into the programs.

- **Qt** is used under the LGPL 3. It stays in separate DLLs that you can replace with your own build of the same version. The link in the table has its source.
- **TagLib** is used under the MPL 1.1, which allows static linking. It is unmodified, and its source is the 2.3.2 release at [taglib.org](https://taglib.org/).
- **zstd** is used under the BSD licence.

ADB is not in the package, because the Android SDK licence does not allow redistributing it. If the user accepts, the launcher downloads Google's own
Platform-Tools 37.0.3 from `dl.google.com`, checks its sha256 and keeps ADB in the user's data folder.

For development only: Unicorn (**GPL-2.0-only**, imported by the comparison tests), Ghidra (Apache-2.0), the Android NDK (its own agreement; nothing from it is redistributed) and
jadx (Apache-2.0).

## Not included

Nothing from Payback 3 is included: see `LEGAL.md`. The icon in `tools/lanzador/payback3-up.svg` is an original drawing.

## Notices

**1. Mesa** — Copyright (c) 2017-2022 Hans-Kristian Arntzen. Copyright (c) 2022 Intel Corporation.

**2. block_compression** — Copyright (c) 2025, Nils Hasenbanck. Copyright (c) 2016-2024, Intel Corporation.

Both under the MIT licence:

> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in
> the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the
> Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
> PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
> ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
