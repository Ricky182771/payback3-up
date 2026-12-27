#!/usr/bin/env bash
# paquete.sh [INFORME] — M8: el RPM de payback3-up. Reúne en build-<versión>/paquete/raiz/ lo que se instala (lanzador, recompilador,
# runtime precompilado, cabecera, metadatos de la versión, documentación y licencias; nada del juego), hace el .tar.gz y llama a
# rpmbuild (sin mock ni sudo: todo en build-<versión>/paquete/rpmbuild). Después hay que pasar scripts/auditar_paquete.sh.
# Necesita haber pasado scripts/build.sh (o reproduce.sh, paso 7) y las fuentes de terceros (scripts/terceros.sh) para las licencias.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
VER=0.8.3 REL=13
P="$BUILD/paquete" T="$TERCEROS"
N="payback3-up-$VER" R="$BUILD/paquete/raiz/payback3-up-$VER"
rm -rf "$P/raiz" "$P/rpmbuild"; mkdir -p "$R" "$P/rpmbuild"/{SOURCES,SPECS,BUILD,RPMS,SRPMS}
ninja -C "$BUILD" -j3 pb3_m4 pb3_cache pb3_config recomp | tail -1
pon() { install -D -m "$1" "$2" "$R/$3"; }   # pon MODO ORIGEN DESTINO

pon 755 tools/lanzador/payback3-up usr/bin/payback3-up
for b in pb3_m4 pb3_cache pb3_config recomp; do pon 755 "$BUILD/$b" "usr/libexec/payback3-up/$b"; llvm-strip "$R/usr/libexec/payback3-up/$b"; done
# El runtime precompilado: el del propio port (rt_pb3) y libbionic recompilada (bionic de AOSP, M8 2). Se enlaza con el juego
# recompilado en el equipo del usuario (--whole-archive).
mkdir -p "$R/usr/lib64/payback3-up"
find "$BUILD/CMakeFiles/rt_pb3.dir" "$BUILD/CMakeFiles/guest_bionic.dir" -name '*.o' | sort > "$P/objetos.txt"
llvm-ar rcsD "$R/usr/lib64/payback3-up/libpb3_rt.a" $(cat "$P/objetos.txt")
llvm-strip -g "$R/usr/lib64/payback3-up/libpb3_rt.a"
pon 644 "$BIONIC_SO" usr/lib64/payback3-up/libbionic.so    # AArch64: la imagen de datos de libbionic que carga el runtime
pon 644 runtime/recomp_rt.hpp usr/share/payback3-up/include/recomp_rt.hpp
pon 644 "targets/$TARGET.meta" "usr/share/payback3-up/targets/$TARGET.meta"
for f in apk meta; do pon 644 "tools/py/$f.py" "usr/share/payback3-up/py/$f.py"; done
for f in protocolo configuracion mantenimiento accesos importar_adb; do pon 644 "tools/lanzador/$f.py" "usr/share/payback3-up/py/$f.py"; done
qt=()
if [ -x build-lanzador/pb3_lanzador ]; then
    qt=(--with qt)
    pon 644 tools/lanzador/payback3-up.svg usr/share/payback3-up/payback3-up.svg
    pon 755 build-lanzador/pb3_lanzador usr/libexec/payback3-up/pb3_lanzador
    llvm-strip "$R/usr/libexec/payback3-up/pb3_lanzador"
    pon 644 paquete/payback3-up.desktop usr/share/applications/payback3-up.desktop
    pon 644 tools/lanzador/payback3-up.svg usr/share/icons/hicolor/scalable/apps/payback3-up.svg
fi
echo "$VER-$REL" > "$P/VERSION"; pon 644 "$P/VERSION" usr/share/payback3-up/VERSION
# Perfil inicial del lanzador, sobre los valores por defecto del port.
"$BUILD/pb3_config" defectos | sed -e 's/^modo = "ventana"$/modo = "sin_bordes"/' \
    -e 's/^idioma = "en_US"$/idioma = "@IDIOMA@"/' -e 's/^version = "auto"$/version = "@VERSION@"/' > "$P/port.toml"
pon 644 "$P/port.toml" usr/share/payback3-up/port.toml
for d in README.md LEGAL.md THIRD_PARTY.md; do pon 644 "$d" "usr/share/doc/payback3-up/$d"; done

# Licencias: THIRD_PARTY.md (qué hay y de quién) y el texto de cada licencia, sacado de las fuentes que se compilaron.
L="usr/share/licenses/payback3-up"
pon 644 THIRD_PARTY.md "$L/THIRD_PARTY.md"
lic() { [ -s "$1" ] || { echo "falta el aviso de licencia $1" >&2; exit 1; }; pon 644 "$1" "$L/$2"; }   # sin él no hay paquete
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
python3 -I - "$T/aosp/bionic/libc" "$R/$L" <<'EOF'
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

[ -z "${SOLO_RAIZ:-}" ] || exit 0   # scripts/build.sh: se usa desde ahí, sin hacer el RPM
tar -C "$BUILD/paquete/raiz" --owner=0 --group=0 --sort=name -czf "$P/rpmbuild/SOURCES/$N.tar.gz" "$N"
sed "s/@VER@/$VER/; s/@REL@/$REL/" paquete/payback3-up.spec > "$P/rpmbuild/SPECS/payback3-up.spec"
rpmbuild "${qt[@]}" --define "_topdir $P/rpmbuild" -bb "$P/rpmbuild/SPECS/payback3-up.spec" > "$P/rpmbuild.log" 2>&1 || { tail -30 "$P/rpmbuild.log"; exit 1; }
for RPM in "$P"/rpmbuild/RPMS/x86_64/payback3-up-*.rpm; do
    echo "RPM: $RPM ($(du -h "$RPM" | cut -f1)), sha256 $(sha256sum "$RPM" | cut -c1-16)"
    rpm -qp --requires "$RPM" | grep -v '^rpmlib' | tr '\n' ' '; echo
    rpm -qlp "$RPM" | wc -l | sed 's/$/ ficheros/'
done | tee "${1:-/dev/null}"
