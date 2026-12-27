#!/usr/bin/env bash
# qt.sh — baja Qt para llvm-mingw y el mismo Qt para este equipo (moc, rcc), de los servidores de Qt, con aqtinstall (pip install aqtinstall).
set -euo pipefail
cd "$(dirname "$0")/../.."
source scripts/env.sh
V=6.10.2 D="$TERCEROS/win/qt"
[ -e "$D/$V/gcc_64/bin/qmake6" ] || python3 -m aqt install-qt linux desktop $V linux_gcc_64 -O "$D" --archives qtbase icu
[ -e "$D/$V/llvm-mingw_64/bin/Qt6Core.dll" ] || python3 -m aqt install-qt windows desktop $V win64_llvm_mingw -O "$D" --archives qtbase
echo "Qt $V: listo"
