#!/usr/bin/env bash
# licencias.sh DESTINO — los avisos de todo lo que llevan los paquetes (RPM y Windows), sacados de las fuentes de scripts/terceros.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
L=$1 T="$TERCEROS"
# Licencias: THIRD_PARTY.md (qué hay y de quién) y el texto de cada licencia, sacado de las fuentes que se compilaron.
lic() { [ -s "$1" ] || { echo "falta el aviso de licencia $1" >&2; exit 1; }; install -D -m 644 "$1" "$L/$2"; }   # sin él no hay paquete
lic THIRD_PARTY.md THIRD_PARTY.md
lic "$T/aosp/bionic/libm/NOTICE" bionic-libm.txt
lic "$T/aosp/arm-optimized-routines/LICENSE" arm-optimized-routines.txt
lic "$T/aosp/llvm-libc/LICENSE" llvm-libc.txt
lic "$T/aosp/compiler-rt-21.1.8.src/LICENSE.TXT" compiler-rt.txt
lic "$T/bc7/basis_universal/LICENSE" basis_universal.txt
lic "$T/bc7/basis_universal/NOTICE" basis_universal-NOTICE.txt
lic "$T/astc-encoder/LICENSE.txt" astc-encoder.txt
lic "$T/dr_libs/LICENSE" dr_libs.txt
lic tools/bc7/gpu/block_compression-LICENSE block_compression.txt
lic tools/bc7/mesa/LICENSE mesa.txt
lic LICENSE LICENSE
# libc de bionic: su NOTICE entero son 260 KB de toda la libc; aquí van las cabeceras de licencia de los ficheros que se usan.
python3 -I - "$T/aosp/bionic/libc" "$L" <<'EOF'
import os, re, sys
libc, out = sys.argv[1:]
def cabecera(f):
    t = open(f, errors="replace").read()
    avisos = [c for c in re.findall(r"/\*.*?\*/", t, re.S) if re.search(r"(?i)copyright|public domain", c)]
    if not avisos:   # no se puede redistribuir sin su aviso
        sys.exit(f"{f}: no se encuentra su aviso de copyright")
    return avisos[0]   # no siempre es el primer comentario: en los de NetBSD va después del $NetBSD$
def junta(nombre, titulo, ficheros):
    vistos, partes = set(), [titulo + "\n"]
    for f in ficheros:
        c = cabecera(f)
        if c not in vistos:
            vistos.add(c); partes.append(f"--- {os.path.relpath(f, os.path.dirname(os.path.dirname(f)))} (y otros con el mismo texto)\n{c}\n")
    open(os.path.join(out, nombre), "w").write("\n".join(partes))
g = libc + "/upstream-openbsd/lib/libc/gdtoa/"
junta("bionic-libc.txt", "Ficheros de bionic/libc (AOSP, etiqueta ndk-r29) compilados en libbionic, con su aviso de copyright:",
      [g + f + ".c" for f in "gethex gmisc hd_init hexnan misc smisc strtod strtodg strtof strtord strtorQ sum ulp".split()] +
      [libc + "/upstream-netbsd/lib/libc/stdlib/rand_r.c", libc + "/upstream-netbsd/common/lib/libc/stdlib/random.c",
       libc + "/stdio/parsefloat.c"] + [libc + f"/bionic/{f}.cpp" for f in "rand strtol strtold wcstod fpclassify".split()])
EOF
