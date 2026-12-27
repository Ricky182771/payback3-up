#!/usr/bin/env bash
# paquete.sh — en Linux: reúne en build-win-<versión>/dist/ el lanzador de Windows con todo lo que necesita (Qt, Python, el recompilador, el
# compilador y las bibliotecas) y hace el instalador .exe y el .zip. Nada del juego: cada PC lo recompila con el APK de su dueño.
# Antes: scripts/terceros.sh, scripts/windows/{dependencias,qt,compilar}.sh. Después, en Windows o con Wine:
# "Payback 3 UP/python/python.exe" -I -X utf8 tests/test_paquete_windows.py "Payback 3 UP"
set -euo pipefail
cd "$(dirname "$0")/../.."
export PB3_BUILD="$PWD/build-win-${TARGET:-3.0.6}"
source scripts/env.sh
W="$TERCEROS/win" D="$TERCEROS/win/descargas" A="$BUILD/dist/Payback 3 UP"
export PB3_MINGW="${PB3_MINGW:-$W/llvm-mingw}"; QT_WIN="${QT_WIN:-$W/qt/6.10.2/llvm-mingw_64}"
STRIP="$PB3_MINGW/bin/llvm-strip"
VER=$(sed -n 's/^VER=\([0-9.]*\) REL=\([0-9]*\)$/\1-\2/p' scripts/paquete.sh)
rm -rf "$BUILD/dist"; mkdir -p "$A"
baja() { if ! echo "$2  $D/$1" | sha256sum -c --status 2>/dev/null; then
  curl -fsSL --retry 3 "$3" -o "$D/$1.tmp"; echo "$2  $D/$1.tmp" | sha256sum -c --quiet; mv "$D/$1.tmp" "$D/$1"; fi; }
pon() { install -D -m 644 "$1" "$A/$2"; }

# Ventana y Qt.
pon "$BUILD/ventana/pb3_lanzador.exe" "Payback 3 UP.exe"
for f in Core Gui Widgets; do pon "$QT_WIN/bin/Qt6$f.dll" "Qt6$f.dll"; done
pon "$QT_WIN/plugins/platforms/qwindows.dll" platforms/qwindows.dll
for f in libc++ libunwind; do pon "$PB3_MINGW/x86_64-w64-mingw32/bin/$f.dll" "$f.dll"; done

# Motor: el mismo árbol que el paquete de Linux.
M=motor S=motor/share/payback3-up
pon tools/lanzador/payback3-up $M/bin/payback3-up
for b in recomp pb3_config; do pon "$BUILD/port/$b.exe" "$M/libexec/payback3-up/$b.exe"; "$STRIP" "$A/$M/libexec/payback3-up/$b.exe"; done
python3 -I scripts/windows/enlace.py "$BUILD/port" "$A/$M/lib64/payback3-up" "$PB3_MINGW/bin/llvm-ar" "$STRIP"
pon "$BIONIC_SO" $M/lib64/payback3-up/libbionic.so
pon runtime/recomp_rt.hpp $S/include/recomp_rt.hpp
for f in win_extras.hpp win_prelude.hpp dlfcn.h sys/mman.h; do pon "runtime/win/$f" "$S/include/win/$f"; done
pon "targets/$TARGET.meta" "$S/targets/$TARGET.meta"
for f in apk meta; do pon "tools/py/$f.py" "$S/py/$f.py"; done
for f in protocolo configuracion mantenimiento importar_adb windows; do pon "tools/lanzador/$f.py" "$S/py/$f.py"; done
echo "$VER" > "$BUILD/VERSION"; pon "$BUILD/VERSION" $S/VERSION

# Python embebible, el de python.org.
baja python-embed.zip 9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38 https://www.python.org/ftp/python/3.13.17/python-3.13.17-embed-amd64.zip
mkdir "$A/python"; unzip -q "$D/python-embed.zip" -d "$A/python"

# Compilador recortado.
baja llvm-mingw-windows.zip 3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797 \
  https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip
if [ ! -e "$W/llvm-mingw-windows/LICENSE.TXT" ]; then
  rm -rf "$W/lw"; mkdir "$W/lw"; unzip -q "$D/llvm-mingw-windows.zip" -d "$W/lw"; rm -rf "$W/llvm-mingw-windows"; mv "$W"/lw/* "$W/llvm-mingw-windows"; rmdir "$W/lw"
fi
python3 -I scripts/windows/compilador.py "$W/llvm-mingw-windows" "$PB3_MINGW" "$A/$S/include" "$A/$M/lib64/payback3-up" "$A/motor/llvm"
echo "llvm-mingw 20261215" > "$A/motor/llvm/VERSION"

# Licencias: las del paquete de Linux más las de lo que solo va aquí.
L=licencias
lic() { [ -s "$1" ] || { echo "falta el aviso de licencia $1" >&2; exit 1; }; pon "$1" "$L/$2"; }
scripts/licencias.sh "$A/$L"
for f in "$W"/install/licencias/*.txt; do lic "$f" "$(basename "$f")"; done
lic "$W/llvm-mingw-windows/LICENSE.TXT" llvm-mingw.txt
lic "$A/python/LICENSE.txt" python.txt
lic /usr/share/common-licenses/LGPL-3 Qt-LGPL-3.txt; lic /usr/share/common-licenses/GPL-3 Qt-GPL-3.txt   # la LGPL 3 remite a la GPL 3
for d in README.md LEGAL.md; do pon "$d" "$d"; done

# Que no falte ninguna DLL: cada una que piden los programas está al lado o es de Windows.
python3 -I scripts/windows/dlls.py "$PB3_MINGW/bin/llvm-objdump" "$A"
(cd "$BUILD/dist" && rm -f ../*.zip && zip -qr -9 "../Payback3UP-$VER-windows.zip" "Payback 3 UP")
makensis -V2 -INPUTCHARSET UTF8 "-DVERSION=$VER" "-DORIGEN=$A" "-DICONO=$BUILD/pb3.ico" "-DSALIDA=$BUILD/Payback3UP-$VER-instalar.exe" paquete/windows/instalador.nsi
ls -lh "$BUILD"/Payback3UP-*
