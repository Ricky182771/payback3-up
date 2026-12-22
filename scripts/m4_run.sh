#!/usr/bin/env bash
# m4_run.sh SALIDA [segundos=60] [VAR=valor...] — M4: el juego recompilado con Vulkan real en una
# ventana SDL3 (build-<versión>/pb3_m4), con los datos internos vacíos al empezar (como un primer arranque).
# PB3_KEEP=1 (en el entorno) conserva las partidas y ajustes de la ejecución anterior.
# Se ignora port.toml (PB3_CONFIG=/dev/null: valores por defecto) y no se pausa al perder el foco, para que
# las medidas no dependan de la configuración del usuario ni de que trabaje en otra ventana.
# memwatch.py deja el LOG de memoria en evidencia/$PB3_EVID/memoria/ (m4 por defecto) y corta el juego antes de agotar la GPU.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
O=$1 T=${2:-60}; shift; [ $# -gt 0 ] && shift
L="$ANALYSIS/evidencia/${PB3_EVID:-m4}/memoria"; mkdir -p "$L"
LOG="$L/$(basename "$O").log"
D="$HOME/.local/share/payback3-pruebas"   # nunca ~/.local/share/payback3: ahí están las partidas de verdad
[ "${PB3_KEEP:-0}" = 1 ] || rm -rf "$D"
rm -rf "$O"
export PB3_CONFIG="${PB3_CONFIG:-/dev/null}" PB3_PAUSE="${PB3_PAUSE:-0}"
mkdir -p "$D/data" "$D/ext" "$O"
# La caché de las pruebas se conserva entre ejecuciones y va aparte de la del usuario (~/.cache/payback3).
export PB3_CACHE="${PB3_CACHE:-$HOME/.cache/payback3-pruebas}"
export PB3_DATA="${PB3_DATA:-$D/data}" PB3_EXT="${PB3_EXT:-$D/ext}"
# PB3_EXE (en el entorno): otro binario, p. ej. $BUILD/count/pb3_m4 (recomp --count).
# PB3_GDB=script.gdb (en el entorno): lo lanza gdb (con ptrace_scope=1 no se puede enganchar después).
GDB=(); [ -z "${PB3_GDB:-}" ] || GDB=(gdb -batch -x "$PB3_GDB" --args)
# MangoHud (FPS, tiempo por frame, RAM y VRAM) si está instalado. PB3_HUD=0 lo quita: al medir, porque
# cuesta tiempo en cada frame; y al validar, porque sus llamadas Vulkan se mezclan con las del juego.
if [ "${PB3_HUD:-1}" != 0 ] && command -v mangohud >/dev/null; then
  export MANGOHUD=1
  [ -e "$HOME/.config/MangoHud/MangoHud.conf" ] ||
    export MANGOHUD_CONFIG="${MANGOHUD_CONFIG:-position=bottom-right,fps,frametime,frame_timing,cpu_stats,gpu_stats,ram,vram}"
fi
# choom: si el OOM killer actúa, que elija al juego y no a la terminal o al escritorio.
env "$@" choom -n 1000 -- "${GDB[@]}" "${PB3_EXE:-$BUILD/pb3_m4}" "$GAME_SO" "$BIONIC_SO" \
  "$ASSETS" "$O" "$T" > "$O/stdout.txt" 2> "$O/stderr.txt" &
PID=$!
J=$PID   # el juego: el propio proceso o, con gdb, su hijo
if [ ${#GDB[@]} -gt 0 ]; then until J=$(pgrep -P "$PID" -x pb3_m4); do kill -0 "$PID"; sleep 0.1; done; fi
python3 -I scripts/memwatch.py "$J" "$LOG" &
W=$!
r=0; wait "$PID" || r=$?
wait "$W" || true
echo "exit=$r" | tee "$O/exit.txt"
grep -E "^\[driver\]|^\[android\] (primer|cierre|COLGADO|Vulkan)|^rt:|^\[(sdl|audio|guion|config|bc7)\]|^\[android\] texturas" "$O/stderr.txt" | head -20 || true
grep "^#" "$LOG"
awk -F'\t' '/^[0-9]/{for(i=2;i<=8;i++){if($i>M[i])M[i]=$i}; if(!n++||$4<a)a=$4} END{printf "memoria: RSS máx %d MB, MemAvailable mín %d MB, GPU máx %d MB (VRAM %d, GTT %d)\n",M[2],a,M[8],M[6],M[7]}' "$LOG"
echo "LOG: $LOG"
