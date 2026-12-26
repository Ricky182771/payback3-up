#!/usr/bin/env bash
# paquete.sh [INFORME] — M8: el RPM de payback3. Reúne en build-<versión>/paquete/raiz/ lo que se instala (lanzador, recompilador,
# runtime precompilado, cabecera, metadatos de la versión, documentación y licencias; nada del juego), hace el .tar.gz y llama a
# rpmbuild (sin mock ni sudo: todo en build-<versión>/paquete/rpmbuild). Después hay que pasar scripts/auditar_paquete.sh.
# Necesita haber pasado scripts/build.sh (o reproduce.sh, paso 7) y las fuentes de terceros (scripts/terceros.sh) para las licencias.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
VER=0.8.3 REL=11
P="$BUILD/paquete" T="$TERCEROS"
N="payback3-$VER" R="$BUILD/paquete/raiz/payback3-$VER"
rm -rf "$P/raiz" "$P/rpmbuild"; mkdir -p "$R" "$P/rpmbuild"/{SOURCES,SPECS,BUILD,RPMS,SRPMS}
ninja -C "$BUILD" -j3 pb3_m4 pb3_cache recomp | tail -1
pon() { install -D -m "$1" "$2" "$R/$3"; }   # pon MODO ORIGEN DESTINO

pon 755 tools/lanzador/payback3 usr/bin/payback3
for b in pb3_m4 pb3_cache recomp; do pon 755 "$BUILD/$b" "usr/libexec/payback3/$b"; llvm-strip "$R/usr/libexec/payback3/$b"; done
# El runtime precompilado: el del propio port (rt_pb3) y libbionic recompilada (bionic de AOSP, M8 2). Se enlaza con el juego
# recompilado en el equipo del usuario (--whole-archive).
mkdir -p "$R/usr/lib64/payback3"
find "$BUILD/CMakeFiles/rt_pb3.dir" "$BUILD/CMakeFiles/guest_bionic.dir" -name '*.o' | sort > "$P/objetos.txt"
llvm-ar rcsD "$R/usr/lib64/payback3/libpb3_rt.a" $(cat "$P/objetos.txt")
llvm-strip -g "$R/usr/lib64/payback3/libpb3_rt.a"
pon 644 "$BIONIC_SO" usr/lib64/payback3/libbionic.so    # AArch64: la imagen de datos de libbionic que carga el runtime
pon 644 runtime/recomp_rt.hpp usr/share/payback3/include/recomp_rt.hpp
pon 644 "targets/$TARGET.meta" "usr/share/payback3/targets/$TARGET.meta"
for f in apk meta; do pon 644 "tools/py/$f.py" "usr/share/payback3/py/$f.py"; done
pon 644 tools/lanzador/protocolo.py usr/share/payback3/py/protocolo.py
qt=()
if [ -x build-lanzador/pb3_lanzador ]; then
    qt=(--with qt)
    pon 755 build-lanzador/pb3_lanzador usr/libexec/payback3/pb3_lanzador
    pon 644 paquete/payback3.desktop usr/share/applications/payback3.desktop
    pon 644 paquete/payback3.svg usr/share/icons/hicolor/scalable/apps/payback3.svg
fi
echo "$VER-$REL" > "$P/VERSION"; pon 644 "$P/VERSION" usr/share/payback3/VERSION
# port.toml por defecto: el de config.cpp con ventana sin bordes, la versión del paquete y el idioma del sistema (lo pone el lanzador).
python3 -I - tools/run/config.cpp "$P/port.toml" <<'EOF'
import sys
s = open(sys.argv[1]).read()
s = s[s.index('kDefault[] = R"(') + 16:]
s = s[:s.index(')";')]
for viejo, nuevo in (('modo = "ventana"   ', 'modo = "sin_bordes"'), ('idioma = "en_US"', 'idioma = "@IDIOMA@"'),
                     ('version = "auto"            # con varias versiones del juego preparadas, cuál abre scripts/jugar.sh, p. ej. "3.0.5"; "auto" = la\n                            # del .so que se le dé o, sin él, la más nueva',
                      'version = "@VERSION@"       # la versión del juego que abre payback3 (la cambia al darle el APK de otra); "auto" = la\n                            # más nueva que esté preparada')):
    assert s.count(viejo) == 1, viejo
    s = s.replace(viejo, nuevo)
open(sys.argv[2], "w").write(s)
EOF
pon 644 "$P/port.toml" usr/share/payback3/port.toml
for d in README.md LEGAL.md THIRD_PARTY.md; do pon 644 "$d" "usr/share/doc/payback3/$d"; done

# Licencias: THIRD_PARTY.md (qué hay y de quién) y el texto de cada licencia, sacado de las fuentes que se compilaron.
L="usr/share/licenses/payback3"
pon 644 THIRD_PARTY.md "$L/THIRD_PARTY.md"
lic() { pon 644 "$T/$1" "$L/$2"; }
lic aosp/bionic/libm/NOTICE bionic-libm.txt
lic aosp/arm-optimized-routines/LICENSE arm-optimized-routines.txt
lic aosp/llvm-libc/LICENSE llvm-libc.txt
lic aosp/compiler-rt-21.1.8.src/LICENSE.TXT compiler-rt.txt
lic bc7/basis_universal/LICENSE basis_universal.txt
lic bc7/basis_universal/NOTICE basis_universal-NOTICE.txt
lic astc-encoder/LICENSE.txt astc-encoder.txt
lic dr_libs/LICENSE dr_libs.txt
pon 644 tools/bc7/gpu/block_compression-LICENSE "$L/block_compression.txt"
pon 644 tools/bc7/mesa/LICENSE "$L/mesa.txt"
# libc de bionic: su NOTICE entero son 260 KB de toda la libc; aquí van las cabeceras de licencia de los ficheros que se usan.
python3 -I - "$T/aosp/bionic/libc" "$R/$L" <<'EOF'
import os, re, sys
libc, out = sys.argv[1:]
def cabecera(f):
    t = open(f, errors="replace").read()
    m = re.search(r"/\*.*?\*/", t, re.S)
    return m.group(0) if m and re.search(r"(?i)copyright|permission|public domain|license", m.group(0)) else None
def junta(nombre, titulo, ficheros):
    vistos, partes = set(), [titulo + "\n"]
    for f in ficheros:
        c = cabecera(f)
        if c and c not in vistos:
            vistos.add(c); partes.append(f"--- {os.path.relpath(f, os.path.dirname(os.path.dirname(f)))} (y otros con el mismo texto)\n{c}\n")
    open(os.path.join(out, nombre), "w").write("\n".join(partes))
g = libc + "/upstream-openbsd/lib/libc/gdtoa/"
junta("bionic-libc.txt", "Ficheros de bionic/libc (AOSP, etiqueta ndk-r29) compilados en libbionic, con su aviso de copyright:",
      [g + f + ".c" for f in "gethex gmisc hd_init hexnan misc smisc strtod strtodg strtof strtord strtorQ sum ulp".split()] +
      [libc + "/upstream-netbsd/lib/libc/stdlib/rand_r.c", libc + "/upstream-netbsd/common/lib/libc/stdlib/random.c",
       libc + "/stdio/parsefloat.c"] + [libc + f"/bionic/{f}.cpp" for f in "rand strtol strtold wcstod fpclassify".split()])
EOF

[ -z "${SOLO_RAIZ:-}" ] || exit 0   # scripts/build.sh: se usa desde ahí, sin hacer el RPM
tar -C "$BUILD/paquete/raiz" --owner=0 --group=0 --sort=name -czf "$P/rpmbuild/SOURCES/$N.tar.gz" "$N"
sed "s/@VER@/$VER/; s/@REL@/$REL/" paquete/payback3.spec > "$P/rpmbuild/SPECS/payback3.spec"
rpmbuild "${qt[@]}" --define "_topdir $P/rpmbuild" -bb "$P/rpmbuild/SPECS/payback3.spec" > "$P/rpmbuild.log" 2>&1 || { tail -30 "$P/rpmbuild.log"; exit 1; }
for RPM in "$P"/rpmbuild/RPMS/x86_64/payback3-*.rpm; do
    echo "RPM: $RPM ($(du -h "$RPM" | cut -f1)), sha256 $(sha256sum "$RPM" | cut -c1-16)"
    rpm -qp --requires "$RPM" | grep -v '^rpmlib' | tr '\n' ' '; echo
    rpm -qlp "$RPM" | wc -l | sed 's/$/ ficheros/'
done | tee "${1:-/dev/null}"
