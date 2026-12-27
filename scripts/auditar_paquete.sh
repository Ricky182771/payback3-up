#!/usr/bin/env bash
# auditar_paquete.sh RPM INFORME [CARPETA_APK] — M8 5: el RPM no lleva nada del juego. Falla si:
#   1. algún fichero del paquete es igual (sha256) a uno del juego: los APK, sus assets (tal cual y descomprimidos), el .so,
#      el C++ generado, los objetos compilados de ese C++, libpb3.so o la caché BC7;
#   2. algún fichero del paquete comparte con el CONTENIDO del juego (APK, assets, .so, caché BC7, C++ generado) un trozo de
#      16 bytes o más (seguro desde 31: winnowing, tools/auditoria/huellas.cpp) que no esté explicado: relleno, tabla en
#      progresión, entero en software que no es el juego, código del port frente a código del juego (nombres de interfaces,
#      plantillas del recompilador; nunca frente a assets), o lista de nombres de API. Reglas: tools/auditoria/explica.py;
#   3. algún símbolo fuerte de los objetos compilados del juego (las funciones recompiladas, g_<dirección>) está definido en
#      los binarios del paquete. Contra el x86 compilado del juego no se buscan trozos: sale del mismo clang y de las mismas
#      funciones en línea de recomp_rt.hpp que el runtime del paquete, y comparte con él secuencias de instrucciones por
#      fuerza (26 millones de trozos en la primera versión de esta auditoría); lo que diría que hay juego son sus símbolos.
# Memoria: ulimit -v 3 GB (la primera versión, sin límite, cargó 26 millones de trozos en Python y la mató el OOM killer).
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
ulimit -v 3000000
RPM=$(realpath "$1") INF=$2 APKS=${3:-$APKS}
W="$BUILD/auditoria"; rm -rf "$W"; mkdir -p "$W/rpm"
(cd "$W/rpm" && rpm2cpio "$RPM" | cpio -idm --quiet)
# PB3_CONTROL=1: control positivo; se mete en el paquete un fichero con 64 bytes del código del .so y 48 de una frase del juego,
# y la auditoría tiene que fallar por ellos.
if [ "${PB3_CONTROL:-0}" = 1 ]; then
  python3 -I - "$GAME_SO" "$DECOMP/Data/Additional/Phrases_data.dat" "$W/rpm/usr/share/payback3-up/control.bin" <<'EOF'
import sys
so, fr = open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read()
i = len(fr) // 2
open(sys.argv[3], "wb").write(b"control\n" + so[0x300000:0x300040] + b"\n" + fr[i:i + 48] + b"\n")
EOF
fi
find "$W/rpm" -type f | sort > "$W/paquete.lst"
[ "$BUILD/huellas" -nt tools/auditoria/huellas.cpp ] || clang++ -O2 -std=gnu++20 tools/auditoria/huellas.cpp -o "$BUILD/huellas"
CACHE_BC7=${PB3_CACHE_BC7:-$HOME/.cache/payback3/bc7}
{ ls "$APKS"/*.apk; find "$ASSETS" "$DECOMP" -type f; echo "$GAME_SO"; find "$GEN/recomp/all" -type f
  [ ! -d "$CACHE_BC7" ] || find "$CACHE_BC7" -type f -size +0; } | sort > "$W/juego.lst"
{ find "$BUILD/CMakeFiles/pb3.dir/generated" -name '*.o'; echo "$BUILD/libpb3.so"; for f in ${PB3_LIBPB3_EXTRA:-}; do echo "$f"; done; } > "$W/compilado.lst"
# Referencias: software que no es el juego. NDK: el de reproduce.sh, solo para leer; todas sus bibliotecas aarch64.
: "${NDK:?pon en NDK la carpeta del Android NDK r30}"
PROPIO=$(git ls-files --cached --others --exclude-standard runtime tools scripts paquete ':!tools/bc7/mesa')   # también lo nuevo aún sin commit
python3 -I -W ignore tools/auditoria/literales.py $PROPIO > "$W/literales.bin"
{ printf "%s\n" $PROPIO | sed "s|^|$PWD/|"; echo "$W/literales.bin"
  printf '%s\n' "$TERCEROS/dr_libs/LICENSE"
  find "$TERCEROS/aosp/bionic/libc" "$TERCEROS/aosp/bionic/libm" "$TERCEROS/aosp/arm-optimized-routines" "$TERCEROS/aosp/llvm-libc/src" \
       "$TERCEROS/aosp/compiler-rt-21.1.8.src/lib/builtins" "$TERCEROS/bc7/basis_universal/transcoder" "$TERCEROS/astc-encoder/Source" \
       "$PWD/tools/bc7/mesa" -type f -size -4M \( -name '*.[chS]' -o -name '*.cpp' -o -name '*.inc' -o -name 'LICENSE*' -o -name 'NOTICE*' -o -name 'COPYING*' \)
  find "$BUILD/CMakeFiles/bc7conv.dir" -name '*.o'   # objetos de terceros del conversor (astcenc, basis_universal, Mesa)
  ls /usr/lib64/{libstdc++.so.6,libc.so.6,libm.so.6,libgcc_s.so.1,ld-linux-x86-64.so.2,libSDL3.so.0,libvulkan.so.1,libzstd.so.1,libpng16.so.16,libcapstone.so.5,libcrypto.so.3,libz.so.1} 2>/dev/null | xargs -r realpath
  if [ -f "$W/rpm/usr/libexec/payback3-up/pb3_lanzador" ]; then
    realpath /usr/lib64/libQt6Core.so.6
  fi
  ls /usr/lib/clang/*/lib/*/libclang_rt.builtins*.a 2>/dev/null || true
  ls /usr/lib64/libVkLayer_khronos_validation.so 2>/dev/null || true   # lleva SPIR-V precompilado (GPU-AV)
  find /usr/share/licenses -type f -size -1M                             # textos de licencia de Fedora
  find /usr/share/icons -name '*.svg' -size -100k                        # SVG de otros
  find "$NDK/toolchains/llvm/prebuilt/linux-x86_64" \( -path '*aarch64-linux-android*' -o -path '*/linux/aarch64/*' -o -name '*aarch64-android*' \) \
       -type f \( -name '*.a' -o -name '*.so' -o -name '*.o' \); } \
  | while read -r f; do [ -f "$f" ] && echo "$f"; done | sort -u > "$W/referencia.lst"
# Nombres del port (R9): su código y el TOML de la versión (los métodos Java del juego que el runtime responde).
{ printf "%s\n" $PROPIO | sed "s|^|$PWD/|"; echo "$PWD/targets/$TARGET.toml"; } > "$W/nombres_propios.lst"

# 1. Trozos contra el contenido del juego.
/usr/bin/time -f "%e s, %M KB" "$BUILD/huellas" 16 16 "$W/paquete.lst" "$W/juego.lst" > "$W/trozos.tsv" 2> "$W/huellas.log"
# 2. Los trozos distintos que no son relleno, uno tras otro (separados por 64 ceros, que no son huella), y se buscan enteros en
#    las referencias con W=1 (todas las ventanas: ninguno se escapa por corto).
python3 -I - "$W" <<'EOF'
import sys
w = sys.argv[1]
vistos, total, abiertos = {}, 0, {}
with open(f"{w}/trozos.tsv") as f:
    for l in f:
        g, gp, p, pp, n, hx = l.rstrip("\n").split("\t")
        total += 1
        q = abiertos.get(p) or abiertos.setdefault(p, open(p, "rb"))
        q.seek(int(pp)); b = q.read(int(n))
        v = vistos.setdefault(b, ["relleno" if len(set(b)) <= 4 else "?", 0, p, pp, g])
        v[1] += 1
with open(f"{w}/fragmentos.bin", "wb") as f, open(f"{w}/fragmentos.tsv", "w") as t:
    for b, (c, n, p, pp, g) in vistos.items():
        if c == "?":
            t.write(f"{f.tell()}\t{len(b)}\t{n}\t{p}\t{pp}\t{g}\n"); f.write(b + bytes(64))
with open(f"{w}/resumen1.txt", "w") as f:
    print(f"{total} trozos, {len(vistos)} distintos, {sum(v[0] == 'relleno' for v in vistos.values())} de relleno", file=f)
EOF
echo "$W/fragmentos.bin" > "$W/fragmentos.lst"
/usr/bin/time -f "%e s, %M KB" "$BUILD/huellas" 16 1 "$W/fragmentos.lst" "$W/referencia.lst" > "$W/explicados.tsv" 2> "$W/huellas2.log"
# 3. Símbolos: los fuertes de los objetos del juego no pueden estar definidos en el paquete.
grep '\.o$' "$W/compilado.lst" | xargs nm --defined-only 2>/dev/null | awk '$2 ~ /^[TDBR]$/ {print $3}' | sort -u > "$W/simbolos_juego.txt"
while read -r f; do file -b "$f" | grep -qE 'ELF|ar archive' && nm --defined-only "$f" 2>/dev/null || true; done < "$W/paquete.lst" \
  | awk 'NF==3 {print $3}' | sort -u > "$W/simbolos_paquete.txt"
comm -12 "$W/simbolos_juego.txt" "$W/simbolos_paquete.txt" > "$W/simbolos_comunes.txt"

# Para la regla de los modismos AArch64: las secciones del .so, y la calibración (lo que libbionic.so comparte con una biblioteca
# aarch64 que no tiene nada del juego: libc++_shared.so del NDK).
secciones() {   # "inicio fin nombre" de cada sección, en bytes del fichero
  readelf -SW "$1" | python3 -I -c 'import re, sys
for m in re.finditer(r"\]\s+(\S+)\s+\S+\s+[0-9a-f]+\s+([0-9a-f]+)\s+([0-9a-f]+)", sys.stdin.read()):
    print(int(m[2], 16), int(m[2], 16) + int(m[3], 16), m[1])'; }
mkdir -p "$W/so"   # todos los .so de los APK (el del juego y los de otros splits), con sus secciones
for a in "$APKS"/*.apk; do unzip -qo "$a" 'lib/arm64-v8a/*.so' -d "$W/so/$(basename "$a" .apk)" 2>/dev/null || true; done
find "$W/so" -name '*.so' | sort > "$W/sos.lst"
while read -r f; do secciones "$f" > "$f.secciones"; done < "$W/sos.lst"
BIO="$W/rpm/usr/lib64/payback3-up/libbionic.so"
[ -f "$BIO" ] || BIO="$BIONIC_SO"   # payback3-up-qt no incluye la biblioteca
echo "$BIO" > "$W/cal_p.lst"; find "$NDK" -path '*sysroot/usr/lib/aarch64-linux-android/libc++_shared.so' > "$W/cal_r.lst"
"$BUILD/huellas" 16 1 "$W/cal_p.lst" "$W/cal_r.lst" 2>/dev/null > "$W/cal.tsv"
secciones "$BIO" > "$W/secciones_bionic.txt"
python3 -I - "$W" > "$W/calibracion.txt" <<'EOF'
import sys
w = sys.argv[1]
sec = [l.split() for l in open(f"{w}/secciones_bionic.txt")]
por = {}
for l in open(f"{w}/cal.tsv"):
    pp, n = int(l.split("\t")[3]), int(l.split("\t")[4])
    s = next((x[2] for x in sec if int(x[0]) <= pp < int(x[1]) and x[2] != "NULL"), "?")
    por.setdefault(s, []).append(n)
for s in (".text", ".eh_frame"):
    v = sorted(por.get(s, [0]))
    print(f"- {s}: {len(v)} trozos comunes; p99 {v[int(len(v) * .99)]} B, máximo {v[-1]} B")
EOF
r=0
python3 -I tools/auditoria/explica.py "$W" "$RPM" > "$INF" || r=$?
tail -1 "$INF"; exit $r
