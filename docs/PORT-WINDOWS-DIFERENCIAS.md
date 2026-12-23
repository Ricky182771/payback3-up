# Diferencias de `windows` respecto a `main`

Rama `windows` comparada con `main` (base: `98a8688`, «Set MIT license and clarify legal notes»).
Incluye el commit `4e517a1` («Port a Windows x64 con llvm-mingw (runtime/win, CMake y documentación)»)
y los cambios del árbol de trabajo que todavía no se han commiteado (22/12/2026).

Resumen: **28 ficheros versionados** cambian respecto a `main` (8 nuevos, 20 modificados) y hay
**3 ficheros nuevos sin seguimiento** (lanzadores de Windows). Ningún fichero del juego, binario ni
código generado está versionado. El port es genérico y no depende de la versión del juego.

## Tabla de ficheros

| Fichero | Estado | Qué cambia respecto a `main` |
|---|---|---|
| `CMakeLists.txt` | M | Bloque `WIN32`: include de `runtime/win`, preludio forzado `-include win_extras.hpp`, `_FILE_OFFSET_BITS=64`, `_CRT_SECURE_NO_WARNINGS`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX`; `find_package(... CONFIG)` de capstone/Opus/zstd/PNG/SDL3 con variables `*_TARGET` y `MATH_LIBS`; `wincompat` STATIC con `win_posix.cpp` enlazada por `rt`, `bc7conv` y `pb3`; `pb3` pasa a OBJECT library con `rt_pb3` y `guest_bionic` propagados (`target_link_libraries` PUBLIC + `target_sources` INTERFACE); sin `-fuse-ld=lld` en `pb3`, sin `BUILD_RPATH`, sin `Vulkan::Vulkan`, `vk_astc_test` y `gpu_bench` solo fuera de Windows; depende de `third_party/win/...` |
| `runtime/win/win_prelude.hpp` | A | Preludio común (forzado con `-include`): `_FILE_OFFSET_BITS=64`, macros `O_CLOEXEC/O_DIRECTORY/O_NOFOLLOW/O_DIRECT/F_*` a 0, `O_BINARY`, `S_ISLNK`, `DT_*`, `mkdir(const char*, int)` inline sobre el `mkdir` de mingw, `pb3_home_env()` (`HOME` → `USERPROFILE` → `.`) y declaraciones de los wrappers POSIX propios |
| `runtime/win/win_extras.hpp` | A | Reexporta `win_prelude.hpp`, `sys/mman.h` y `dlfcn.h` (es el fichero que se pasa a `-include`) |
| `runtime/win/win_posix.cpp` | A | Implementación POSIX sobre WinAPI/UCRT: modo binario por defecto (`_set_fmode(_O_BINARY)`), `mmap`/`munmap`/`mprotect` (VirtualAlloc; ficheros con `MapViewOfFile`), `dlopen`/`dlsym`/`dlclose`/`dlerror` (traduce `libvulkan.so*` → `vulkan-1.dll`), `setenv` (`_putenv_s` + `_tzset`), `kill`, `gettid` (GetCurrentThreadId), `fsync` (`_commit`), `pread`/`pread64`, `pipe`, `fcntl` (dup/flag), `ioctl` (ENOTTY), `setpriority`, `strerror_r` (GNU), `fmemopen` (fichero temporal), `open_memstream` (stub), `posix_memalign`/`aligned_alloc` con registro de bloques alineados y `win_free` (`_aligned_free` o `free` de CRT), `win_aligned_alloc`, `dl_iterate_phdr` (llama una vez con datos vacíos) |
| `runtime/win/dlfcn.h` | A | Cabecera mínima de `dlfcn` (`RTLD_LAZY/NOW/LOCAL/GLOBAL`, `RTLD_DEFAULT/NEXT`) para Windows |
| `runtime/win/elf.h` | A | Cabecera ELF64 mínima (tipos, `Elf64_Ehdr/Phdr/Shdr/Sym/Rela`, `R_AARCH64_*`, `PT_*`, `DT_*`, etc.) que necesita `tools/common/elf_image.hpp` |
| `runtime/win/sys/mman.h` | A | `PROT_*`, `MAP_*`, `MAP_FAILED`, declaraciones de `mmap`/`munmap`/`mprotect` |
| `runtime/win/sys/ioctl.h` | A | `_IO`, `_IOR`, `_IOW` mínimos y declaración de `ioctl` |
| `runtime/win/sys/resource.h` | A | `PRIO_*` mínimos y declaración de `setpriority` |
| `runtime/android/driver.cpp` | M | `PB3_STOP`: un valor vacío, ausente o `"-"` significa «sin parada» (`run_free`); antes solo el vacío, que Windows no puede pasar en una variable de entorno |
| `runtime/android/looper.cpp` | M | Rama `_WIN32` entera sin epoll: `Looper` con `mutex`/`condition_variable`/`wake`, sondeo de descriptores CRT con `_get_osfhandle`, `GetFileType` y `PeekNamedPipe`, `pending` para fds sin callback, espera en tramos de 2 ms; `ALooper_wake`, `addFd` y `removeFd` pasan a funciones `sh_*_impl`/`*_impl` con variante Windows y variante epoll (Linux sin cambios funcionales) |
| `runtime/android/vulkan.cpp` | M | `#include <pthread.h>` (lo usa `vk_tex.inc`); `stop_name()` trata `PB3_STOP` vacío/cadena como sin parada (`"-"`); `proc_status()` devuelve vacío en Windows (no hay `/proc`); `vk_load()` carga `vulkan-1.dll` con `dlopen` en Windows en vez de `libvulkan.so` + selector de drivers de Mesa |
| `runtime/libc_host.cpp` | M | En Windows, `clock_gettime`/`gettimeofday`/`nanosleep`/`usleep`/`readdir` dejan de usar `FWD(...)` (el `timespec`/`timeval`/`dirent` de mingw no coincide con el de bionic arm64). Nuevos shims `sh_clock_gettime` (escribe `{int64, int64}`; REAL/COARSE/MONOTONIC/BOOTTIME con `::clock_gettime`, PROCESS/THREAD_CPUTIME con `GetProcessTimes`/`GetThreadTimes`), `sh_gettimeofday` (`{int64, int64}`), `sh_nanosleep`, `sh_usleep` (con diagnóstico `PB3_DIAG_USLEEP`), `win_sleep_ns` (`timeBeginPeriod(1)` vía `winmm.dll` cargada con `LoadLibraryA` + `sleep_for` y `SwitchToThread` en el último tramo), `sh_readdir` (devuelve un `dirent` con diseño bionic: `d_name` en +19, `d_type` 4 para `.`/`..` y 0 para el resto); `sh_wmemchr` con wrapper para la sobrecarga de mingw; `sh_open` traduce los flags `O_*` de bionic arm64 a `_O_*` de la CRT y añade `_O_BINARY`; `sh_stat` rellena el `struct stat` de asm-generic con los campos de mingw (blksize 4096, blocks, atime/mtime/ctime con nanosegundos 0) |
| `runtime/shims.cpp` | M | En Windows: `free` llama a `win_free`, `memalign` a `win_aligned_alloc`, y `mallopt` no llama a `malloc_trim` |
| `runtime/sync.cpp` | M | Rama `_WIN32` completa (Linux intacta) para pthread en memoria del invitado: tablas dirección → objeto del anfitrión; `GMutex` (normal/recursivo/errorcheck, con `owner`/`count`), `GCond` (con `seq` y reloj REALTIME/MONOTONIC), `std::shared_mutex` para rwlock, `GSem` propio con `mutex`/`cv`; reconoce los inicializadores estáticos de bionic (`0`, `1<<14`, `2<<14`) y para `PTHREAD_COND_INITIALIZER`; `sh_pthread_cond_timedwait` lee el `timespec` del invitado como dos `int64` (no reinterpreta el de mingw); `sh_sem_wait`/`sem_post`/`sem_init`; `sync_objects()`/`find_sync_shim()` con las mismas firmas que Linux |
| `runtime/threads.cpp` | M | En Windows: `make_ctx` y `BionicTls` se asignan con `win_aligned_alloc` y se liberan con `win_free`; `sh_qsort` usa `std::qsort` con el contexto en `thread_local` (mingw no tiene `qsort_r`) |
| `scripts/terceros.sh` | M | Wrapper `gitw` para Git Bash/MSYS: pasa `-C` en formato Windows (`cygpath -w`) con `MSYS_NO_PATHCONV=1`, evitando que los patrones de sparse-checkout (`/libm/`…) se conviertan en `C:/Program Files/Git/libm/`; fuera de MSYS usa `git` normal |
| `scripts/jugar_windows.ps1` | A (sin seguimiento) | Lanzador PowerShell: fija `PATH` (toolchain, SDL3, `third_party/win/install/bin`), comprueba `pb3_m4.exe`, `libpayback3.so`, `libbionic.so` y assets; guarda datos/caché/capturas/`port.toml` en `%LOCALAPPDATA%\payback3-win`; opciones `-Segundos` (por defecto 86400), `-Traza`, `-LimpiarCache`; fija `PB3_PAUSE=0`, `PB3_AUDIO=1`, `PB3_NOTRACE=1` y `PB3_SHOT_EVERY=1000000000` |
| `scripts/jugar_windows.bat` | A (sin seguimiento) | Envoltorio de `scripts/jugar_windows.ps1` con `powershell -NoProfile -ExecutionPolicy Bypass`; hace `pause` si se lanza sin argumentos |
| `jugar_windows.bat` | A (sin seguimiento) | Envoltorio en la raíz del repo: doble clic para jugar; pasa los argumentos a `scripts\jugar_windows.ps1` y hace `pause` si se lanza sin argumentos |
| `tests/test_config.cpp` | M | Nueva prueba: `save_options` sobre un `port.toml` ya existente debe reemplazarlo (regresión del modo de ventana que no se guardaba en Windows); incluye `<fstream>` |
| `tools/bc7/bc7cache.cpp` | M | `open` con `O_BINARY`; `std::rename` de POSIX sustituido por `std::filesystem::rename` (en Windows el `rename` de la CRT falla si el destino existe); `.string()` en `std::filesystem::path` antes de pasarlo a `std::string`/`open`/`unlink`/`printf`/`load` |
| `tools/bc7/gpu_bench.cpp` | M | `fs::path::stem().string().c_str()` en `printf` (antes `.c_str()` implícito de `path`) |
| `tools/bc7/pb3_cache.cpp` | M | `mem_available_mb()` devuelve 4096 en Windows (no hay `/proc/meminfo`); `pb3_home_env()` para la carpeta de caché; `.string()` en rutas `std::filesystem` pasadas a `read_amct`, `std::string`, `printf` |
| `tools/libc/build_bionic_aosp.sh` | M | Añade `-I"$B/libm/upstream-freebsd/lib/msun/ld128"` a `LIBMF` para que compilen las `*l.c` que incluyen `invtrig.h`/`k_expl.h` |
| `tools/py/reconcile.py` | M | Si `llvm-dwarfdump` no existe (llvm-mingw no lo trae), usa `llvm-objdump --dwarf=frames` para leer las FDE |
| `tools/run/audio.cpp` | M | Hilo alimentador que vacía `audio_pop` hacia una reserva PCM de `kReserveMs = 120` ms (el hilo de audio SDL solo lee de la reserva; el alimentador va en `THREAD_PRIORITY_ABOVE_NORMAL`); `feed` sube la prioridad del hilo de audio en Windows (`THREAD_PRIORITY_HIGHEST` + `AvSetMmThreadCharacteristicsW("Pro Audio")` vía `avrt.dll` cargada dinámicamente); `FeedClock` ya no imprime en `stderr` desde el hilo de audio (solo cuenta `late`/`slow`, se informan al final); hint `SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES` a `1024`; `start()` crea la reserva y su tamaño (`hz * frame_bytes * 120 / 1000`) y muestra «reserva 120 ms; latencia ~…»; `apply()` notifica al alimentador; comentarios actualizados |
| `tools/run/config.cpp` | M | `#include <windows.h>` en Windows; `load_config` crea directorios reconociendo `/` y `\`; `save_options` cierra el `ifstream` antes de escribir y en Windows reemplaza con `MoveFileExA(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` (el `std::rename` de C no pisa un fichero existente en Windows; antes los cambios se quedaban en `port.toml.nuevo`) |
| `tools/run/pb3_m3.cpp` | M | `pb3_home_env()` en Windows para la carpeta personal por defecto |
| `tools/run/pb3_m4.cpp` | M | `pb3_home_env()` en Windows; comentario/`setenv("PB3_STOP", "-")` en vez de vacío; no fija el hint SDL `wayland,x11` en Windows; `std::filesystem::absolute(...).string()` |
| `docs/PORT-WINDOWS.md` | A | Documentación inicial del port a Windows (estado, herramientas, capa `runtime/win`, adaptaciones, errores, compilación, re-port). Desactualizada en algunas partes: dice que aún no se ejecutó el juego completo y describe `pb3` como estático; el estado real está en este documento y en el uso |

## Comportamiento nuevo visible para el jugador

- El juego completo (`pb3_m4.exe` con el `.so` recompilado y `libbionic.so`) arranca, muestra el menú
  renderizado con Vulkan y se puede jugar partida (guardado normal).
- Sonido con SDL3/WASAPI: reserva de 120 ms, hilo de audio con prioridad alta y mezclador del juego
  alimentado por un hilo aparte; sin cortes mientras la reserva aguante los tirones.
- `port.toml` guarda las opciones (modo de ventana `ventana`/`completa`/`sin_bordes`, HUD, teclas,
  ratón…) al cambiarlas desde el menú del juego.
- Lanzadores nuevos para Windows: `jugar_windows.bat` (raíz) y `scripts/jugar_windows.bat` /
  `scripts/jugar_windows.ps1`; datos en `%LOCALAPPDATA%\payback3-win`.

## Notas de estado de git

- `main` está en `98a8688`; `windows` tiene encima el commit `4e517a1` y, además, los cambios sin
  commitear de la tabla anterior (los ficheros modificados y los tres lanzadores nuevos).
- No hay cambios en `runtime/android/opensl.cpp` respecto a `main` en el estado final (los
  diagnósticos temporales de audio se retiraron).
- `third_party/`, `generated/`, `analysis/` y `build-*` siguen ignorados por git.
