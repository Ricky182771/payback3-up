"""compilador.py LLVM_WINDOWS LLVM_LINUX SHARE_INCLUDE LIB SALIDA — recorta llvm-mingw a lo que usa el lanzador: clang y lld para x86-64, las
cabeceras que incluye el código recompilado y las bibliotecas que enlaza. Los nombres salen de preguntar al propio clang."""
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

win, linux, inc, lib, salida = (Path(a).resolve() for a in sys.argv[1:])
clang = [str(linux / "bin/clang++"), "--target=x86_64-w64-mingw32"]


def copia(relativa):
    destino = salida / relativa
    if not destino.exists():
        destino.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(win / relativa, destino)


for f in ("clang++.exe", "clang.exe", "clang-23.exe", "ld.lld.exe", "libclang-cpp.dll", "libc++.dll", "libunwind.dll", "libwinpthread-1.dll"):
    if (win / "bin" / f).exists():
        copia(Path("bin", f))
copia(next(p.relative_to(win) for p in (win / "bin").glob("libLLVM-*.dll")))
for cfg in (win / "bin").glob("*.cfg"):
    if cfg.name.startswith(("x86_64-", "mingw32-common")) and "uwp" not in cfg.name:
        copia(cfg.relative_to(win))
copia("LICENSE.TXT")

# Cabeceras: las que abre una unidad con lo mismo que incluye el código recompilado.
with tempfile.TemporaryDirectory() as t:
    f = Path(t, "p.cpp")
    f.write_text('#include "recomp_rt.hpp"\n#include <cmath>\n#include <cstring>\n')
    r = subprocess.run([*clang, "-M", f"-I{inc}/win", f"-I{inc}", "-include", f"{inc}/win/win_extras.hpp", "-std=gnu++20", "-O2", "-mfma",
                        "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-D_CRT_SECURE_NO_WARNINGS", "-D_FILE_OFFSET_BITS=64", str(f)],
                       check=True, capture_output=True, text=True).stdout
comunes = (linux / "x86_64-w64-mingw32/include").resolve()   # en la versión de Windows esa carpeta es include/
n = 0
for a in shlex.split(r.replace("\\\n", " ")):
    real = Path(a).resolve()
    if real.is_relative_to(comunes):
        copia(Path("include") / real.relative_to(comunes)); n += 1
    elif real.is_relative_to(linux):
        copia(real.relative_to(linux)); n += 1
assert n > 100, "clang no ha usado las cabeceras de llvm-mingw"
print(f"{n} cabeceras")

# Bibliotecas: todas las -l de una orden de enlace completa.
libs = set()
for p in lib.glob("*.enlace"):
    libs |= {l.strip()[2:] for l in p.read_text().splitlines() if l.startswith("-l")}
r = subprocess.run([*clang, "-static", "-fuse-ld=lld", "-###", os.devnull, "-o", os.devnull], capture_output=True, text=True).stderr
orden = shlex.split([l for l in r.splitlines() if l.startswith(' "')][-1])
libs |= {a[2:] for a in orden if a.startswith("-l")}
sys_lib = Path("x86_64-w64-mingw32/lib")
for a in orden:
    if a.endswith((".o", ".a")) and Path(a).resolve().is_relative_to(linux):
        copia(Path(a).resolve().relative_to(linux))
for l in sorted(libs):
    hallada = [f for f in ((l[1:],) if l.startswith(":") else (f"lib{l}.a", f"{l}.lib")) if (win / sys_lib / f).exists()]
    assert hallada, f"falta -l{l}"
    copia(sys_lib / hallada[0])
for extra in ("libucrt.a", "libucrtbase.a", "libmsvcrt.a", "libc++abi.a"):   # las nombran otras desde dentro
    if (win / sys_lib / extra).exists():
        copia(sys_lib / extra)
print(f"{len(libs)} bibliotecas; {sum(p.stat().st_size for p in salida.rglob('*') if p.is_file()) >> 20} MB")
