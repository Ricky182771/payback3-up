# Payback 3 UP (Unofficial Port)

Payback 3, the Android game, running natively on x86-64 Linux and Windows by recompiling the copy you already own.

> Unofficial fan project. No game files included.
>
> **Windows branch.** This branch (`windows`) adds an x86-64 Windows port built with `llvm-mingw` on top
> of `main`, which keeps targeting Linux. See [docs/PORT-WINDOWS.md](docs/PORT-WINDOWS.md) for the port
> notes and [docs/PORT-WINDOWS-DIFERENCIAS.md](docs/PORT-WINDOWS-DIFERENCIAS.md) for the full list of
> changes against `main` (both in Spanish).

## What it is, and what it is not

- It is a **static, ahead-of-time recompilation**. The game's AArch64 machine code is translated to C++ once, on your computer, and compiled to a normal x86-64 library.
- It is **not an emulator** and it does not use a JIT. No game code is translated while you play.
- It **does not include the game**. You need the APK files from your own installed copy.

## Status

| | |
|---|---|
| Game version | **3.0.5** only (the Play Store version in December 2026). Any other version is rejected |
| System | Linux (tested on Fedora 45 with an AMD GPU) and Windows x86-64 (tested on Windows with an NVIDIA GPU, built with `llvm-mingw`) |
| Works | Menus, starting the campaign and playing its first mission, saving and loading, sound, keyboard and mouse, adjustable interface size. On Windows: Vulkan rendering, menus and gameplay, saving and loading, continuous audio and options persisted in `port.toml` |
| Not available | Online services, ads and purchases: the game believes it is offline |
| Not tested | The whole campaign, multiplayer, physical gamepads (only simulated input), NVIDIA and Intel GPUs on Linux, other distributions, other GPUs and drivers on Windows |

**Performance:** on a Radeon 610M with 6 GB of RAM it reaches 60 FPS in quiet areas and drops during chases and fights.

## How it works

1. **Launcher** (`payback3` on Linux; `jugar_windows.bat` / `scripts/jugar_windows.ps1` on Windows): on Linux it checks your APKs, extracts the game library and assets, and runs the steps below; on Windows the launcher starts the game with the already extracted data and shows where the cache and captures are.
2. **Metadata** (`targets/`): addresses, sizes and hashes that tell the recompiler where each function starts and ends. They contain no game code.
3. **Recompiler** (`recomp`): decodes the ARM instructions with Capstone and writes equivalent C++.
4. **clang and lld** (with `llvm-mingw` on Windows): compile that C++ and link it with the runtime into `libpb3.so` on Linux, or into `pb3_m4.exe` on Windows.
5. **Runtime**: stands in for Android (JNI, threads, files, audio) and passes Vulkan calls to your driver. On Windows, `runtime/win/` provides a small POSIX layer over WinAPI/UCRT (`mmap`, `dlopen`, `pipe`, `stat`, `readdir`, …), `vulkan.cpp` loads `vulkan-1.dll`, and the looper uses condition variables instead of epoll. The Windows changes do not depend on the game version.
6. **libbionic**: Android's math functions and part of its C library, built from AOSP source, because glibc's results are slightly different.
7. **Texture converter** (`pb3_cache`): turns the game's ASTC textures into BC7, which PC graphics cards can read, and caches them.

```
your APKs -> launcher -> libpayback3.so -> recomp -> C++ -> clang -> libpb3.so -> pb3_m4 (the game window)
                      -> assets -> pb3_cache -> BC7 cache ----------------------^
```

More detail in [docs/TECHNICAL.md](docs/TECHNICAL.md).

## Requirements

An x86-64 CPU with AVX2 and FMA and a GPU with Vulkan and BC7 textures.

**Linux:** these Fedora packages:

```sh
sudo dnf install clang lld llvm cmake ninja-build git curl tar xz python3-capstone capstone-devel opus-devel \
  SDL3-devel libpng-devel libzstd-devel vulkan-loader-devel vulkan-headers vulkan-tools mesa-vulkan-drivers zenity android-tools
```

**Windows:** the `llvm-mingw` toolchain (clang/clang++, lld and UCRT; tested with clang 23.1.8), CMake 4, Ninja, Python 3,
Git Bash and a Vulkan driver providing `vulkan-1.dll`. The third-party libraries are not fetched by `scripts/terceros.sh`
for Windows: they must be built with the same `llvm-mingw` and placed under `third_party/win/` (ignored by git):

- `third_party/win/SDL3/SDL3-3.4.22/x86_64-w64-mingw32` (SDL3 3.4.22)
- `third_party/win/install` (zlib 1.3.1, libpng 1.6.50, zstd 1.5.7, capstone 5.0.3, opus 1.5.2; DLLs in `bin/`)
- `third_party/win/Vulkan-Headers/include` (Vulkan headers 1.4.371 plus `vulkan/vk_enum_string_helper.h` from
  Vulkan-Utility-Libraries `vulkan-sdk-1.4.370.0`)

Measured on a Ryzen 5 7520U (4 cores, 8 threads) with three parallel jobs (Linux):

| Step | Time | Disk |
|---|---|---|
| Downloading third-party sources (7 MB over the network) | about 20 s, depends on your connection | 28 MB |
| Building the port | 1 min 20 s | 80 MB |
| Preparing the game (first run only) | about 8 min 30 s | 750 MB, plus your APK files (190 MB) |

**RAM:** 8 GB recommended. Each compiler process uses up to about 530 MB. The game uses up to 1.2 GB, plus up to 1.5 GB of graphics memory, which integrated GPUs
take from the same RAM. Keep about 3 GB of disk space free for the whole process.

## Getting the game files

Use your own copy, installed from the Play Store. The game is split into several APK files and you need all of them.

On the phone, enable *Developer options* (tap *Build number* seven times) and *USB debugging*, connect the cable and accept the prompt. Then, on the PC (Git Bash or any shell with `adb`):

```sh
adb devices                                   # your phone must appear as "device"
mkdir -p ~/payback3-apk && cd ~/payback3-apk
for p in $(adb shell pm path net.apex_designs.pb3 | sed 's/^package://'); do adb pull "$p"; done
ls                                            # base.apk, split_config.arm64_v8a.apk and a few more
```

Do not share these files.

## Building

```sh
git clone https://github.com/Ricky182771/payback3-up ~/payback3-up        # the address of this repository
cd ~/payback3-up
scripts/terceros.sh                           # downloads third-party sources into third_party/ (7 MB)
scripts/build.sh                              # builds the port and creates ./payback3
```

None of this needs the game files. If the download is interrupted, run `scripts/terceros.sh` again: it keeps what was already complete.

### Windows

The Windows port lives in the `windows` branch. It is built directly with CMake and `llvm-mingw` (see
[docs/PORT-WINDOWS.md](docs/PORT-WINDOWS.md) for the detailed steps and for regenerating the game code):

```powershell
git clone -b windows https://github.com/Ricky182771/payback3-up ~/payback3-up
cd ~/payback3-up
bash scripts/terceros.sh                       # in Git Bash; third_party/win/ libraries must also be present
$toolchain = "C:\llvm-mingw"                   # folder that contains bin\clang.exe (x86_64 UCRT build)
$env:Path = "$toolchain\bin;" + $env:Path
cmake -S . -B build-3.0.5 -G Ninja -DTARGET:STRING=3.0.5 -DTERCEROS=third_party `
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-3.0.5 --target pb3_m4 pb3_cache test_config test_bc7 -- -j4
```

The game code generated from your APK (`generated/3.0.5/...`) and `libbionic.so` are not in git; they are produced
locally as described in [docs/PORT-WINDOWS.md](docs/PORT-WINDOWS.md). Use `-DTARGET:STRING=3.0.5` (typed as a string;
otherwise CMake may store `3`).

## Usage

Linux:

```sh
./payback3 ~/payback3-apk                     # first time: prepares the game, then opens it
./payback3                                    # after that
```

**The first start is slow.** After the recompilation, the first load takes about 75 s while the game and the driver fill their caches. Later loads take about 26 s. If you
interrupt the preparation, it continues where it stopped. The launcher's messages are in Spanish.

| Action | Keyboard and mouse | Gamepad |
|---|---|---|
| Move, drive | W A S D | left stick, RT and LT |
| Camera | mouse or arrow keys | right stick |
| Shoot / aim | left click / right click | RB / LT |
| Jump, or climb in aircraft / descend | Space / left Shift | A / B |
| Enter or leave a vehicle / interact | E / F | Y / X |
| Next weapon | Q or mouse wheel | LB |
| Map / pause | M / Esc | Back / Start |
| Show all controls / release the mouse | F1 / hold left Alt | |

Keys can be changed in the game (*Options > Controls*) or in `~/.config/payback3/port.toml`, which also sets the resolution, window mode, interface size, language and
mouse sensitivity. Every option is explained in the file, in Spanish.

Saved games are in `~/.local/share/payback3/partidas/`. `./payback3 --limpiar` deletes everything that can be generated again and asks before touching saves or
settings. `./payback3 --ayuda` lists the other options.

Windows: double-click `jugar_windows.bat` in the repository root (or run `scripts\jugar_windows.bat` /
`scripts\jugar_windows.ps1`). It starts `build-3.0.5\pb3_m4.exe` with the extracted game data, the recompiled
library, the BC7 cache, audio enabled and traces off. Options of the PowerShell launcher:

- `-Segundos N`: play at most N seconds (default: no time limit; close the window to exit).
- `-Traza`: enable the `T*.txt` trace files in the output folder (slower and much larger).
- `-LimpiarCache`: clear the cache and output folders before starting.

Set `PB3_TOOLCHAIN` to your `llvm-mingw` folder if it is not in the launcher's default location. Data, cache,
captures and `port.toml` are kept in `%LOCALAPPDATA%\payback3-win\`, outside the repository, with the same keys
and sections as the Linux `port.toml`. The Windows launcher expects the APK contents already extracted and the
game code generated; see [docs/PORT-WINDOWS.md](docs/PORT-WINDOWS.md).

## Common problems

- **"Ese APK es la versión..."**: your APK is not 3.0.5. Update the game in the Play Store and copy the files again. Newer versions need changes in the port.
- **"Falta el código del juego para arm64"**: you copied only `base.apk`. Copy every APK.
- **"no admite texturas BC7"** or **"Vulkan no funciona"**: install the Vulkan driver for your GPU and check it with `vulkaninfo --summary`.
- **The computer runs out of memory while preparing the game**: close other programs and use fewer jobs, for example `PB3_TRABAJOS=1 ./payback3`.
- **Something stopped working after updating the port**: run `scripts/build.sh` and then `./payback3 --reconstruir`.
- **The game closes with an error**: open an issue with the output of `./payback3 --diagnostico`. Remove personal paths first.
- **Windows: configuration error about capstone, SDL3, PNG, zstd or Opus**: the libraries under `third_party/win/` are missing or were built with another toolchain; see *Requirements*.
- **Windows: `test_config.exe` or `test_bc7.exe` exits with `0xC0000135`**: `SDL3.dll` or a dependency DLL is not found. Add the SDL3 `bin` folder and `third_party\win\install\bin` to `PATH`.
- **Windows: audio has small gaps right after starting**: the 120 ms buffer is still filling; it should be continuous once the cache is warm. If it persists, check the output of `audio.txt` in the output folder.
- **Windows: the game window does not open or a test seems hung**: install the GPU Vulkan driver (`vulkan-1.dll`) and close the stuck process with `taskkill /PID <pid> /F`. When running `pb3_m4.exe` by hand, make sure `PB3_PAUSE=0`, `PB3_AUDIO=1` and `PB3_STOP` are set as the launcher does.

## Contributing

Small pull requests are welcome. **Never upload game files, or code generated from the game.** Run `scripts/check-clean.sh` before each commit and read
[AGENTS.md](AGENTS.md). The Windows port lives in the `windows` branch; its design, solved issues and update notes are in
[docs/PORT-WINDOWS.md](docs/PORT-WINDOWS.md) and [docs/PORT-WINDOWS-DIFERENCIAS.md](docs/PORT-WINDOWS-DIFERENCIAS.md).

This project was developed with AI coding agents.

## License
Released under the MIT License. Third-party components keep their own licenses; see THIRD_PARTY.md

## Disclaimer

> **Unofficial project.** Not affiliated with or endorsed by Apex Designs.
> This repository contains no game code or assets. You must provide your own
> legally obtained copy of Payback 3. All trademarks belong to their owners.
