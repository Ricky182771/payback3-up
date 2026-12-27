#!/usr/bin/env bash
# instalacion_limpia.sh RPM EVIDENCIA — M8 6: el paquete en un HOME vacío, siguiendo solo el README, sin instalarlo en el
# sistema (eso lo hace el usuario con dnf): se desempaqueta con rpm2cpio en una raíz aparte y se usa su /usr/bin/payback3-up
# (busca lo demás junto a sí, como instalado). Los HOME de prueba van dentro de build-<versión>.
#   1. APK de una versión anterior: rechazado, sin dejar nada a medias.
#   2. Primera vez con el APK de TARGET hasta jugar guiones/mision1.txt; tiempos de cada paso.
#   3. Segunda vez: directo al juego; carga de la partida (caché MipGen).
#   4. Volver a dar el APK (como al reinstalar): se extrae otra vez y la carga NO debe volver a los ~50 s.
#   5. Otro HOME: SIGKILL a mitad de la extracción y a mitad de la recompilación; al seguir, termina; libpb3 igual que en 2.
#   6. Lo que queda en HOME tras desinstalar (el paquete no toca HOME).
# SOLO="3 4": solo esos pasos, sobre lo que dejó una ejecución anterior (añade al informe).
# Memoria: memwatch vigila al lanzador mientras prepara (clang) y al juego; choom para que el OOM elija el juego; -j3.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
RPM=$(realpath "$1") E=$2
APK="$APKS" VIEJO="${APKS_VIEJO:?pon en APKS_VIEJO la carpeta con los APK de una versión no admitida}"
PRUEBA="$BUILD/instalacion-limpia"; mkdir -p "$PRUEBA"
ZIP="$PRUEBA/pb3-$TARGET.apks"   # los mismos APK en un .apks (zip con los splits), para el paso 5
[ -s "$ZIP" ] || python3 -I -c 'import glob, os, sys, zipfile
with zipfile.ZipFile(sys.argv[2] + ".tmp", "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(glob.glob(sys.argv[1] + "/*.apk")): z.write(f, os.path.basename(f))
os.replace(sys.argv[2] + ".tmp", sys.argv[2])' "$APK" "$ZIP"
RAIZ="$PRUEBA/raiz" H1="$PRUEBA/home" H2="$PRUEBA/home-cortes"
paso() { [ -z "${SOLO:-}" ] || [[ " $SOLO " == *" $1 "* ]]; }
mkdir -p "$E"
if [ -z "${SOLO:-}" ]; then
  rm -rf "$RAIZ" "$H1" "$H2"; mkdir -p "$RAIZ" "$H1" "$H2"
  (cd "$RAIZ" && rpm2cpio "$RPM" | cpio -idm --quiet)
fi
P="$RAIZ/usr/bin/payback3-up"
MEM="$ANALYSIS/evidencia/m8/memoria"; mkdir -p "$MEM"
# lanza HOME NOMBRE ARGS...: el lanzador como lo abriría el usuario (sin terminal), con el entorno de un usuario nuevo.
lanza() {
  local h=$1 n=$2; shift 2
  env -i HOME="$h" USER="$USER" PATH=/usr/bin:/bin LANG="${LANG:-es_ES.UTF-8}" XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" \
    WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-}" DISPLAY="${DISPLAY:-}" DBUS_SESSION_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS:-}" \
    PB3_INTERFAZ=texto PB3_TRABAJOS=3 PB3_PAUSE=0 PB3_PRESENT=mailbox ${PB3_EXTRA:-} \
    setsid choom -n 1000 -- "$P" "$@" > "$E/$n.txt" 2>&1 < /dev/null &
  L=$!
  python3 -I scripts/memwatch.py "$L" "$MEM/$n.lanzador.log" & W=$!
}
# vigila_juego NOMBRE: memwatch también al juego en cuanto aparece
vigila_juego() {
  local j=""
  until j=$(pgrep -P "$L" -x pb3_m4 2>/dev/null); do kill -0 "$L" 2>/dev/null || return 0; sleep 0.2; done
  python3 -I scripts/memwatch.py "$j" "$MEM/$1.juego.log" &
}
espera() { r=0; wait "$L" || r=$?; wait "$W" 2>/dev/null || true; }   # deja la salida en r (sin $(): wait solo ve a sus hijos)
juego_de() { ls -d "$1/.local/state/payback3/registros"/* | tail -1; }
marca() { awk -F'\t' -v m="$2" '$1==m{printf "%.1f", $3/1000}' "$(juego_de "$1")/marcas.tsv" 2>/dev/null; }
arbol() { (cd "$1" && find . -path ./.cache/mesa_shader_cache -prune -o -path ./.cache/radv_builtin_shaders -prune -o -type f -print | sort | sed 's|/[^/]*$||' | uniq -c | sort -k2); }
GUION="$PWD/scripts/guiones/mision1.txt"
INF="$E/instalacion_limpia.md"
[ -z "${SOLO:-}" ] || { echo; echo "# Repetición de los pasos $SOLO — $(date '+%F %T')"; } >> "$INF"
[ -n "${SOLO:-}" ] || { echo "# Instalación limpia — $(date '+%F %T')"; echo; echo "RPM: $(basename "$RPM") ($(du -h "$RPM" | cut -f1)), raíz $RAIZ, HOME $H1 y $H2"
  echo "Equipo: $(nproc) hilos, $(free -m | awk '/Mem:/{print $2}') MB de RAM; PB3_TRABAJOS=3 (regla de las pruebas: -j3)"; echo; } > "$INF"

# mision1.txt empieza desde una partida nueva, como m4_run.sh: en 3 y 4 se juega con datos vacíos aparte (PB3_DATA y PB3_EXT
# mandan sobre los del lanzador), sin tocar la partida que dejó el paso 2; las cachés sí son las del usuario.
vacia() { rm -rf "$H1/vacia"; mkdir -p "$H1/vacia/data" "$H1/vacia/ext"; echo "PB3_DATA=$H1/vacia/data PB3_EXT=$H1/vacia/ext"; }
if paso 1; then
echo "== 1. APK viejo"
lanza "$H1" 1_viejo "$VIEJO"; espera
{ echo "## 1. APK de una versión anterior ($VIEJO)"; echo; echo "salida $r:"; echo '```'; cat "$E/1_viejo.txt"; echo '```'
  echo "Lo que queda en HOME:"; echo '```'; arbol "$H1"; echo '```'; } >> "$INF"
{ [ "$r" = 1 ] && ! [ -e "$H1/.local/share/payback3/juego" ] && ! [ -e "$H1/.cache/payback3" ]; } || { echo "1: FALLO"; exit 1; }

fi
if paso 2; then
echo "== 2. primera vez"
t0=$(date +%s.%N)
PB3_EXTRA="PB3_INPUT_PLAY=$GUION PB3_SEGUNDOS=900" lanza "$H1" 2_primera "$APK"; vigila_juego 2_primera; espera
t=$(echo "$(date +%s.%N) - $t0" | bc)
{ echo; echo "## 2. Primera vez (APK $TARGET hasta el final de mision1.txt)"; echo; echo "salida $r, total $(printf %.0f "$t") s"; echo '```'
  grep -v "^  .*%" "$E/2_primera.txt"; echo '```'
  echo "Juego: fin de la carga (menú) $(marca "$H1" menu) s, empieza la partida $(marca "$H1" juego) s, final del guion $(marca "$H1" juego_fin) s"
  cat "$H1/.local/state/payback3/lanzador.log" | sed 's/^/    /'; } >> "$INF"
grep -q '^juego_fin' "$(juego_de "$H1")/marcas.tsv"
sha256sum "$H1"/.cache/payback3/lib/*/libpb3.so > "$E/libpb3_H1.sha256"

fi
if paso 3; then
echo "== 3. segunda vez"
t0=$(date +%s.%N)
PB3_EXTRA="PB3_INPUT_PLAY=$GUION PB3_SEGUNDOS=900 $(vacia)" lanza "$H1" 3_segunda; vigila_juego 3_segunda; espera
t=$(echo "$(date +%s.%N) - $t0" | bc)
{ echo; echo "## 3. Segunda vez"; echo; echo "salida $r, total $(printf %.0f "$t") s"; echo '```'; cat "$E/3_segunda.txt"; echo '```'
  echo "Juego: fin de la carga (menú) $(marca "$H1" menu) s, empieza la partida $(marca "$H1" juego) s, final del guion $(marca "$H1" juego_fin) s"; } >> "$INF"
grep -q '^juego_fin' "$(juego_de "$H1")/marcas.tsv"

fi
if paso 4; then
echo "== 4. otra vez el APK (como al reinstalar)"
stat -c '%n %s %Y' "$H1/.local/share/payback3/juego/$TARGET/base.apk" > "$E/base_apk_antes.txt"
PB3_EXTRA="PB3_INPUT_PLAY=$GUION PB3_SEGUNDOS=900 $(vacia)" lanza "$H1" 4_reinstalar "$APK"; vigila_juego 4_reinstalar; espera
stat -c '%n %s %Y' "$H1/.local/share/payback3/juego/$TARGET/base.apk" > "$E/base_apk_despues.txt"
{ echo; echo "## 4. Volver a dar el APK (se extrae otra vez)"; echo; echo "salida $r"; echo '```'; grep -v "^  .*%" "$E/4_reinstalar.txt"; echo '```'
  echo "base.apk antes: $(cat "$E/base_apk_antes.txt"); después: $(cat "$E/base_apk_despues.txt")"
  echo "Juego: fin de la carga (menú) $(marca "$H1" menu) s, empieza la partida $(marca "$H1" juego) s, final del guion $(marca "$H1" juego_fin) s"; } >> "$INF"
grep -q '^juego_fin' "$(juego_de "$H1")/marcas.tsv"
rm -rf "$H1/vacia"
fi

if paso 7; then   # (va antes del 5 para usar el HOME del 2; se numera aparte para no cambiar los demás)
echo "== 7. control: base.apk con otra fecha"
B="$H1/.local/share/payback3/juego/$TARGET/base.apk"; F=$(stat -c %Y "$B")
M="$H1/.cache/payback3/juego"; cp -a "$M" "$M.antes"   # MipGen reescribe su caché con la fecha falsa: se restaura después
touch -d @1600000000 "$B"   # lo único que cambia: la fecha del APK que ve getPackageCodePath (identidad de MipGen)
PB3_EXTRA="PB3_INPUT_PLAY=$GUION PB3_SEGUNDOS=900 $(vacia)" lanza "$H1" 7_control; vigila_juego 7_control; espera
{ echo; echo "## 7. Control: la misma instalación con base.apk en otra fecha (MipGen no reconoce su caché)"; echo; echo "salida $r"
  echo "Juego: fin de la carga (menú) $(marca "$H1" menu) s, empieza la partida $(marca "$H1" juego) s, final del guion $(marca "$H1" juego_fin) s"; } >> "$INF"
touch -d @"$F" "$B"; rm -rf "$H1/vacia" "$M"; mv "$M.antes" "$M"
fi

if paso 5; then
echo "== 5. cortes con SIGKILL"
corta() {   # corta NOMBRE CONDICIÓN: SIGKILL a todo el grupo del lanzador cuando se cumple
  until eval "$2"; do kill -0 "$L" 2>/dev/null || { echo "terminó antes del corte"; return 1; }; sleep 0.1; done
  kill -9 -- -"$L"; wait "$L" 2>/dev/null || true; wait "$W" 2>/dev/null || true
}
lanza "$H2" 5a_corte_extraccion "$ZIP"
corta 5a '[ "$(du -sm "$H2/.local/share/payback3/juego/$TARGET.tmp" 2>/dev/null | cut -f1)" -gt 80 ] 2>/dev/null'
{ echo; echo "## 5. Cortes con SIGKILL (HOME $H2, con el .apks $ZIP)"; echo; echo "### a. a mitad de la extracción"; echo '```'; arbol "$H2"; echo '```'; } >> "$INF"
OBJ="$H2/.cache/payback3/obra/*/obj.tmp"
# Sin ningún juego terminado, abrir payback3-up vuelve a pedir el APK: se le da otra vez y se corta a mitad de la recompilación.
PB3_EXTRA="PB3_SOLO_PREPARAR=1" lanza "$H2" 5b_corte_recompilacion "$ZIP"
corta 5b '[ "$(ls $OBJ 2>/dev/null | grep -c "\.o$")" -ge 60 ]'
{ echo "### b. se vuelve a abrir con el APK y se corta a mitad de la recompilación"
  echo '```'; grep -v "^  .*%" "$E/5b_corte_recompilacion.txt"; echo '```'; } >> "$INF"
{ echo "objetos terminados: $(ls $OBJ | grep -c '\.o$'), a medias (.o.tmp): $(ls $OBJ | grep -c '\.tmp$')"; echo '```'; arbol "$H2"; echo '```'; } >> "$INF"
PB3_EXTRA="PB3_SOLO_PREPARAR=1" lanza "$H2" 5c_sigue; espera
sha256sum "$H2"/.cache/payback3/lib/*/libpb3.so > "$E/libpb3_H2.sha256"
{ echo "### c. sigue hasta el final"; echo; echo "salida $r"; echo '```'; grep -v "^  .*%" "$E/5c_sigue.txt"; echo '```'
  echo "libpb3 tras los cortes: $(cut -c1-16 "$E/libpb3_H2.sha256"); sin cortes (2): $(cut -c1-16 "$E/libpb3_H1.sha256")"
  [ "$(cut -d' ' -f1 "$E/libpb3_H2.sha256")" = "$(cut -d' ' -f1 "$E/libpb3_H1.sha256")" ] && echo "**libpb3 IDÉNTICA**" || echo "**libpb3 DISTINTA**"
  echo '```'; arbol "$H2"; echo '```'; } >> "$INF"

fi
if paso 6; then
echo "== 6. lo que queda en HOME"
{ echo; echo "## 6. Tras desinstalar (el RPM no toca HOME): lo que queda en $H1"; echo '```'
  du -sh "$H1"/.local/share/payback3/* "$H1"/.cache/payback3/* "$H1"/.config/payback3 "$H1"/.local/state/payback3 2>/dev/null; echo '```'; } >> "$INF"
fi
echo "informe: $INF"
