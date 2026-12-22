# Port a Windows x86-64 — estado y guía

Rama: `windows` (cambios sobre `main`, en `origin`).
Objetivo: compilar `payback3-up` en Windows x64 con `llvm-mingw` (clang 23, UCRT, `ld.lld`) y
poder repetir el port cuando el repositorio o la versión del juego cambien.

> **Alcance validado:** se compilan todas las herramientas y los ejecutables del port, y pasan
> `test_config` y `test_bc7`. También se genera `generated/comun/bionic` (`libbionic.so` y su C++
> recompilado) con el pipeline del repo. **Todavía no se ha ejecutado el juego completo en
> Windows** (falta el lanzador de Windows y preparar el APK del usuario); ver "Pendiente".

## Estado actual

- `relocdump.exe` y `recomp.exe`: compilados en `build-3.0.5`.
- `test_bc7.exe`: compilado y ejecutado (`bc7: correcto`, código 0).
- `test_config.exe`: compilado y ejecutado (`config: correcta`, código 0). Necesita `SDL3.dll`
  en el `PATH` (`third_party/win/SDL3/SDL3-3.4.22/x86_64-w64-mingw32/bin`).
- `pb3_m3.exe`, `pb3_m4.exe`, `pb3_cache.exe`: compilados y enlazados. Por ahora `pb3` se enlaza
  con `generated/3.0.5/juego_vacio.cpp`; no hay código del juego recompilado en `generated/`.
- `generated/comun/bionic`: generado con `scripts/bionic.sh` (libbionic de AOSP → AArch64 →
  recomp → C++): 457 funciones, 46 369 instrucciones, 100 % traducidas, 8 ficheros.
- `scripts/check-clean.sh`: pasado antes del commit.

## Herramientas y dependencias (fuera de git)

- Toolchain: `F:\Payback3-PC\llvm-mingw-20261215-ucrt-x86_64` (clang/clang++ 23.1.8, target
  `x86_64-w64-windows-gnu`). CMake 4.0.1, Ninja, Python 3.13 y Git Bash (`C:\Program Files\Git\bin\bash.exe`).
- `third_party/win/SDL3/SDL3-3.4.22/x86_64-w64-mingw32` (SDL3 3.4.22, `SDL3::SDL3`).
- `third_party/win/install`: zlib 1.3.1, libpng 1.6.50 (`PNG::PNG`), zstd 1.5.7
  (`zstd::libzstd_static`), capstone 5.0.3 (`capstone::capstone`), opus 1.5.2 (`Opus::opus`).
- `third_party/win/Vulkan-Headers/include`: cabeceras Vulkan copiadas de
  `F:\Payback3-PC\Vulkan-Headers\include` (`VK_HEADER_VERSION 371`). Además se descargó
  `vulkan/vk_enum_string_helper.h` de Vulkan-Utility-Libraries, etiqueta `vulkan-sdk-1.4.370.0`
  (la de `main` usa `VK_DRIVER_ID_MESA_ETNAVK`, que no está en estas cabeceras). En Windows no se
  enlaza `Vulkan::Vulkan`: `vulkan.cpp` carga `vulkan-1.dll` con `dlopen`.
- `third_party/*` y `generated/*` están ignorados por git.

### Checkouts dispersos de `third_party/` en Git Bash

En Git Bash (MSYS), al pasar patrones como `/libm/` a `git.exe`, MSYS los convertía en
`C:/Program Files/Git/libm/` y los repositorios quedaban vacíos o incompletos (pasó con
`bc7/basis_universal`, `aosp/bionic`, `aosp/llvm-libc`, `aosp/arm-optimized-routines` y
`astc-encoder`). `scripts/terceros.sh` ya usa un wrapper `gitw` que pasa las rutas `-C` en formato
Windows y desactiva la conversión solo para git (`MSYS_NO_PATHCONV=1`), así que en Git Bash basta:

```bash
bash scripts/terceros.sh
```

Si un checkout anterior quedó corrupto, se puede reparar con `git -C` desde PowerShell:

```powershell
$env:MSYS_NO_PATHCONV = "1"
git -C third_party/aosp/bionic sparse-checkout set --no-cone /libm/ /libc/async_safe/include/ /libc/bionic/ /libc/include/ /libc/kernel/android/uapi/ /libc/kernel/uapi/asm-arm64/ /libc/kernel/uapi/asm-generic/ /libc/kernel/uapi/linux/ /libc/private/ /libc/stdio/ /libc/upstream-netbsd/ /libc/upstream-openbsd/
```

(o borrar la carpeta afectada y volver a ejecutar `scripts/terceros.sh`).

## Capa Windows nueva (`runtime/win/`)

- `win_prelude.hpp`: se fuerza con `-include` en todos los objetivos. Define `_FILE_OFFSET_BITS 64`,
  macros `O_CLOEXEC`/`O_DIRECTORY`/`O_NOFOLLOW`/`O_DIRECT`/`O_NONBLOCK`/`O_LARGEFILE` a 0,
  `O_BINARY`, `F_GETFD`/`F_SETFD`/`F_GETFL`/`F_SETFL` si mingw no las declara, sobrecarga
  `mkdir(const char*, int)` (llama al `mkdir` de mingw `io.h`; `rmdir` ya existe y no se redefine),
  `pb3_home_env()` (`HOME` → `USERPROFILE` → `.`) y declara los wrappers POSIX propios.
- `win_extras.hpp`: preludio forzado + `sys/mman.h` + `dlfcn.h`.
- `sys/mman.h`, `dlfcn.h`, `sys/ioctl.h`, `sys/resource.h`, `elf.h`: cabeceras mínimas propias
  (tipos/constantes ELF64 y `R_AARCH64_*` para `tools/common/elf_image.hpp`).
- `win_posix.cpp`: implementación de `mmap`/`munmap`/`mprotect` (VirtualAlloc), `dlopen`/`dlsym`/
  `dlclose`/`dlerror` (traduce `libvulkan.so*` → `vulkan-1.dll`), `setenv` (`_putenv_s` + `_tzset`),
  `kill`, `gettid`, `fsync` (`_commit`), `pread`/`pread64`, `pipe` (`_pipe`), `fcntl` (dup/flag),
  `ioctl` (ENOTTY), `setpriority`, `strerror_r` (GNU), `fmemopen` (tmpfile), `open_memstream` (stub),
  `posix_memalign`/`aligned_alloc` con registro + `win_free` (`_aligned_free` o `_free_base`),
  `dl_iterate_phdr` vacío y modo binario por defecto (`_set_fmode(_O_BINARY)`).

## Adaptaciones al runtime y herramientas

- `runtime/sync.cpp`: rama `_WIN32` con tablas propias dirección → objeto del anfitrión
  (`GMutex` normal/recursivo/errorcheck, `GCond` con `seq` + reloj REALTIME/MONOTONIC,
  `std::shared_mutex`, semáforo propio). Reconoce los inicializadores estáticos de bionic
  (`0`, `1<<14`, `2<<14`) y deja el `kind` en +16 como glibc. La rama Linux queda intacta.
- `runtime/threads.cpp`: `win_aligned_alloc`/`win_free` para `Ctx`, `BionicTls` y la pila TLS;
  `sh_qsort` usa `std::qsort` con contexto `thread_local` (mingw no tiene `qsort_r`).
- `runtime/shims.cpp`: `free`/`memalign` usan el registro de asignación alineada en Windows;
  `mallopt` no llama a `malloc_trim`.
- `runtime/libc_host.cpp`: `sh_wmemchr` usa un wrapper en Windows (mingw declara `wmemchr` con
  retorno `const wchar_t*`); `sh_open` traduce los flags `O_*` de bionic arm64 a los de la CRT
  (`_O_CREAT`, `_O_EXCL`, `_O_TRUNC`, `_O_APPEND`, `_O_BINARY`); `sh_stat` rellena el `struct stat`
  de asm-generic con los campos de mingw; `sh_readdir` devuelve un `dirent` con el diseño de bionic
  (d_name en +19, `d_type` 4 para `.`/`..`, 0 para el resto).
- `runtime/android/looper.cpp`: rama Windows sin epoll: `condition_variable` + `wake` y sondeo de
  descriptores CRT con `_get_osfhandle`/`PeekNamedPipe`/`GetFileType`; `ALooper_wake` despierta
  `poll_once`.
- `runtime/android/vulkan.cpp`: incluye `<pthread.h>` (para `pthread_self` de `vk_tex.inc`);
  `vk_load()` carga `vulkan-1.dll` en Windows; `proc_status()` devuelve vacío (no hay `/proc`).
- `tools/run/pb3_m4.cpp` y `pb3_m3.cpp`: `pb3_home_env()` en Windows; `pb3_m4` no fuerza el hint
  de SDL `wayland,x11` en Windows y convierte `std::filesystem::absolute(...)` a `.string()`.
- `tools/bc7/bc7cache.cpp`: aperturas binarias, `.string()` en rutas de `std::filesystem`, `rename`
  de POSIX sustituido por `std::filesystem::rename` (la CRT falla si el destino existe), `load()`
  con `.string()`.
- `tools/bc7/pb3_cache.cpp`, `tools/bc7/gpu_bench.cpp`: `.string()` en rutas y `HOME`.
- `tools/libc/build_bionic_aosp.sh`: añade `-I.../libm/upstream-freebsd/lib/msun/ld128` a `LIBMF`
  para que compilen las `*l.c` que incluyen `invtrig.h`/`k_expl.h`.
- `tools/py/reconcile.py`: si no existe `llvm-dwarfdump` (llvm-mingw no lo trae), usa
  `llvm-objdump --dwarf=frames`, que da las mismas líneas FDE.
- `scripts/terceros.sh`: wrapper `gitw` para Git Bash/MSYS (ver arriba).
- `CMakeLists.txt`: bloque `WIN32` (rutas de `runtime/win`, preludio forzado, `_FILE_OFFSET_BITS=64`,
  paquetes `CONFIG` y variables de objetivo para capstone/opus/zstd/png/SDL3, sin `PkgConfig`);
  biblioteca `wincompat` con `win_posix.cpp` enlazada por `rt`, `bc7conv` y `pb3`; `pb3` estático en
  Windows; sin `-lm`, sin `Vulkan::Vulkan`, sin `BUILD_RPATH`; se omiten `gpu_bench` y `vk_astc_test`.

## Errores ya resueltos (útiles al re-portar)

- `TARGET` en CMakeCache quedaba en `3` si se pasaba `-DTARGET=3.0.5`; usar `-DTARGET:STRING=3.0.5`.
- Al añadir `std::filesystem::path` en Windows, convertir a `.string()` antes de pasarlo a
  `std::string`, `c_str()`, `open`, `unlink`, `load`, `read_amct` o `printf %s`.
- `mkdir`/`rmdir`: mingw ya declara `mkdir(const char*)` y `rmdir(const char*)` en `io.h`;
  no llamar a `_mkdir`/`_rmdir` (no declarados con esos nombres en clang 23).
- `wmemchr` en mingw: sobrecargada; usar wrapper con `const_cast`.
- `vk_enum_string_helper.h`: si la versión de `main` referencia enums que no están en las
  cabeceras Vulkan copiadas, descargar la etiqueta de Vulkan-Utility-Libraries que corresponda.
- `test_config.exe` termina con `0xC0000135` (`STATUS_DLL_NOT_FOUND`) si `SDL3.dll` no está en
  el `PATH`.

## Cómo configurar y compilar

En PowerShell, con `llvm-mingw\bin` primero en el `PATH`:

```powershell
$env:Path = "F:\Payback3-PC\llvm-mingw-20261215-ucrt-x86_64\bin;" + $env:Path
cmake -S . -B build-3.0.5 -G Ninja -DTARGET:STRING=3.0.5 -DTERCEROS=third_party `
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-3.0.5 --target relocdump recomp test_bc7 test_config pb3_m3 pb3_m4 pb3_cache
```

Para ejecutar `test_config`:

```powershell
$env:Path = "F:\Payback3-PC\llvm-mingw-20261215-ucrt-x86_64\bin;$PWD\third_party\win\SDL3\SDL3-3.4.22\x86_64-w64-mingw32\bin;" + $env:Path
.\build-3.0.5\test_config.exe
.\build-3.0.5\test_bc7.exe "$env:TEMP\pb3_bc7"
```

Para regenerar libbionic (en Git Bash normal; no poner `MSYS_NO_PATHCONV=1` en el entorno porque
rompe las rutas `/c/...` que reciben `clang.exe` y las herramientas):

```bash
export PATH="/f/Payback3-PC/llvm-mingw-20261215-ucrt-x86_64/bin:$PATH"
bash scripts/bionic.sh
```

## Cómo re-portar una versión nueva del juego

El port es genérico: los cambios de Windows están en `runtime/win/`, `CMakeLists.txt` y unos pocos
`#ifdef _WIN32` en runtime/herramientas. No dependen de la versión del juego. Para una versión nueva
(p. ej. `TARGET=3.0.6`):

1. **Herramientas (una vez por máquina)**: tener `llvm-mingw` (clang/clang++, UCRT, lld), CMake ≥ 3.25,
   Ninja, Python 3 y Git Bash en el `PATH`.
2. **Dependencias de `third_party/` (una vez; ignoradas por git)**:
   - `bash scripts/terceros.sh` en Git Bash (ya parcheado para MSYS). Debe bajar también
     `aosp/bionic`, `aosp/llvm-libc`, `aosp/arm-optimized-routines`, `aosp/compiler-rt-21.1.8.src`,
     `astc-encoder` y `bc7/basis_universal`.
   - Librerías de Windows en `third_party/win/install` (capstone, opus, zstd, libpng, zlib) y SDK
     `third_party/win/SDL3/SDL3-3.4.22/x86_64-w64-mingw32`, compiladas con el mismo llvm-mingw.
   - Cabeceras Vulkan en `third_party/win/Vulkan-Headers/include` + `vk_enum_string_helper.h`
     de la etiqueta correspondiente de Vulkan-Utility-Libraries.
   - `generated/<TARGET>/` y `generated/comun/bionic/` NO van en git; se regeneran:
     `python -I tools/py/target.py cabeceras targets/<TARGET>.toml generated/<TARGET>` y
     `bash scripts/bionic.sh`.
3. **Configurar y compilar** con los comandos de la sección anterior cambiando `3.0.5` por `<TARGET>`.
4. **Si el repo upstream cambia**, revisar/reaplicar en este orden:
   - `CMakeLists.txt`: bloque `WIN32`, `wincompat`, `pb3` estático y sustituciones de `PkgConfig::*`,
     `m`, `Vulkan::Vulkan` y `BUILD_RPATH`.
   - `runtime/win/`: si código nuevo llama a una función POSIX que falte, añadir declaración en
     `win_prelude.hpp` e implementación en `win_posix.cpp`.
   - `runtime/sync.cpp`: mantener la rama `#else _WIN32` (tablas propias de mutex/cond/rwlock/sem).
   - `runtime/threads.cpp`: asignación alineada con `win_aligned_alloc`/`win_free` y `qsort` propio.
   - `runtime/shims.cpp`: `free`/`memalign` con el registro de memoria alineada; `mallopt`.
   - `runtime/libc_host.cpp`: `sh_open`, `sh_stat`, `sh_readdir` y `sh_wmemchr` en Windows; si
     upstream añade un `FWD(...)` nuevo, comprobar que exista en Windows o escribir shim.
   - `runtime/android/looper.cpp`: rama Windows sin epoll.
   - `runtime/android/vulkan.cpp`: `#include <pthread.h>`, `vk_load()` con `vulkan-1.dll`,
     `proc_status()` vacío.
   - `tools/run/pb3_m3.cpp`, `pb3_m4.cpp`: `pb3_home_env()`, hint SDL solo fuera de Windows y
     `.string()` en `std::filesystem::path`.
   - `tools/bc7/bc7cache.cpp`: `rename` con `std::filesystem::rename`, aperturas binarias y `.string()`.
   - `tools/py/reconcile.py`: fallback a `llvm-objdump --dwarf=frames`.
   - `scripts/terceros.sh`: mantener `gitw` para MSYS.
   - Cualquier `.cpp` nuevo del repo que use `mmap`, `dlopen`, `stat`, `readdir`, `fork`... revisar
     con `grep` de las funciones declaradas en `runtime/win/win_prelude.hpp`.
5. **Comprobaciones**: ejecutar `test_config`, `test_bc7` y `scripts/check-clean.sh` antes de cada
   commit (nada del juego ni binarios en git; `third_party/`, `generated/`, `build-*` están
   ignorados). No meter direcciones del juego en el código (usar nombres de `target.hpp`).

## Pendiente para jugar en Windows

1. Portar el lanzador (`tools/lanzador/payback3`, hoy script Python para Linux): rutas XDG,
   extracción del APK, resolución de metadatos con `meta.py`/`target.py`, recompilación del `.so`
   con `recomp` + `clang++`/`ld.lld` y lanzamiento de `pb3_m4`/`pb3_cache` con rutas de Windows.
2. Generar `generated/3.0.5/recomp/all` con `targets/3.0.5.meta` y compilarlo con llvm-mingw
   (sustituyendo `pb3` de `juego_vacio`), o completar el pipeline de `scripts/ghidra.sh` si se
   necesita reanálisis con Ghidra (no instalado en esta máquina).
3. Probar `pb3_m3` y `pb3_m4` con los APK extraídos y assets, validar Vulkan/BC7, entrada, audio y
   caché; adaptar `scripts/build.sh`/`scripts/paquete.sh` o crear un script de build Windows.
