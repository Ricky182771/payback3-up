# vivo.inc.sh — para los guiones que dirigen el juego en vivo por un FIFO (paneles.sh, mapa.sh): se carga con "source" después
# de fijar R (el informe). Cada paso lee el estado del juego y escribe BIEN o MAL en R; "fallos" los cuenta.
fallos=0 RUN=
rm -f "$R"
cerrar() { [ -z "$RUN" ] || { echo "0 fin" 1<> "$F"; wait $RUN || true; rm -f "$F"; RUN=; }; }
trap cerrar EXIT
abrir() {   # abrir SALIDA [VAR=...]: abre el juego dirigido por un FIFO
    O=$1 F=$1.fifo E=$1/stderr.txt; shift
    rm -f "$F"; mkfifo "$F"
    scripts/m4_run.sh "$O" 900 PB3_INPUT_PLAY="$F" PB3_NOTRACE=1 PB3_SHOT_EVERY=100000 PB3_PRESENT=mailbox "$@" > "$O.run" 2>&1 &
    RUN=$!
    until grep -q 'primer vkQueuePresent' "$E" 2>/dev/null; do sleep 0.3; kill -0 $RUN 2>/dev/null || { cat "$O.run"; exit 1; }; done
    sleep 8   # shortcut: un "espera" que llega por el FIFO antes de que el juego cargue no se cumple nunca; esperar lo evita
}

vivo() { kill -0 $RUN 2>/dev/null || { echo "el juego ya no está" | tee -a "$R"; exit 1; }; }
ev() { local e; for e in "$@"; do vivo; echo "0 $e" 1<> "$F"; done; }
lee() {   # lee TIPO DATO: el valor de una línea nueva del registro
    local n c v; c=$(wc -l < "$E")
    ev "lee $1 $2"
    for n in $(seq 100); do
        v=$(tail -n +$((c + 1)) "$E" | grep -m1 "guion\] $2 = " | sed 's/.*= //') && [ -n "$v" ] && { echo "$v"; return; }
        sleep 0.05
    done
    echo "?"
}
cumple() { awk -v a="$1" -v o="$2" -v b="$3" 'BEGIN{exit !(a != "?" && ((o=="=="&&a==b)||(o=="!="&&a!=b)||(o=="<"&&a<b)||(o==">"&&a>b)))}'; }
paso() {   # paso "qué" "u8 kMenu == 1"... ("= NOMBRE VALOR == 2": un número ya leído): comprueba todo y lo apunta
    local que=$1 ok=1 vals="" t n o v x c; shift
    for c in "$@"; do
        read -r t n o v <<< "$c"
        if [ "$t" = "=" ]; then read -r t n x o v <<< "$c"; else x=$(lee "$t" "$n"); fi
        vals+=" $n=$x"; cumple "$x" "$o" "$v" || ok=0
    done
    printf '%-5s %s:%s\n' "$([ $ok = 1 ] && echo BIEN || echo MAL)" "$que" "$vals" | tee -a "$R"
    [ $ok = 1 ] || fallos=$((fallos + 1))
}
hasta() {   # hasta SEGUNDOS "u8 kMenu == 1": espera a que se cumpla
    local t n o v i; read -r t n o v <<< "$2"
    for i in $(seq $(($1 * 5))); do cumple "$(lee "$t" "$n")" "$o" "$v" && return 0; sleep 0.2; done
    return 1
}
k() { ev "tecla abajo $1"; sleep 0.1; ev "tecla arriba $1"; sleep "${2:-0.5}"; }
b() { ev "boton abajo $1"; sleep 0.1; ev "boton arriba $1"; sleep "${2:-0.5}"; }
rueda() { ev "tecla abajo Wheel $1" "tecla arriba Wheel $1"; sleep "${2:-0.5}"; }
toque() { ev "toque abajo 0 $1 $2"; sleep 0.1; ev "toque arriba 0 $1 $2"; sleep 1.2; }
foto() { local n=$1 i; ev "foto $n"; for i in $(seq "${2:-100}"); do [ -s "$O/foto_$n.png" ] && { sleep 0.3; return; }; vivo; sleep 0.1; done; [ "${2:-100}" = 100 ] || { echo "MAL   la espera no se cumplió ($n)" | tee -a "$R"; exit 1; }; }
pausa() { k Escape 1; hasta 5 "u8 kMenu == 1" && hasta 5 "i32 kMenuAnim == 256"; }
registro() { tail -n +$(($1 + 1)) "$E" | grep -c "$2" || true; }
ICONO_AIRDROP="0.165 0.077" ICONO_CHAT="0.104 0.077" ICONO_MUNICION="0.226 0.077"   # a 1280x720 y a 1920x1080: escalan con la pantalla

# Del menú principal a la partida libre en helicóptero (los mismos menús que entrada.txt); luego se baja a pie.
esp() { ev "espera $1 $2 $3 $4 ${5:-60}"; foto "espera_$((++nesp))" 600; }   # lo que va detrás de un "espera" queda retenido: la foto dice cuándo se cumplió
listo() { esp i32 kMenuAnim == 256 "${1:-10}"; }
nesp=0
partida_libre() {   # partida_libre SALIDA [VAR=...]
    abrir "$@"
    esp u8 kMenu == 1 150; listo 30
    k Return; listo; k Down 0.3; k Down 0.3; k Down 0.3; k Return; listo; k Down 0.3; k Return; listo   # PLAY, CUSTOM, MODE
    for i in 13 4 11 8; do ev "pon kMenuItem $i"; sleep 0.3; k Return; [ $i = 8 ] || listo; done           # FREE ROAM, VEHICLE, HELICOPTER, PLAY
    esp u8 kMenu == 0 90
    for i in $(seq 40); do ev hud; sleep 0.3; tail -n 30 "$E" | grep 'hud modo' | tail -1 | grep -qv 'sin control' && break; b a 1; done   # "How to play"
    sleep 2
    k E 5
    paso "partida libre, a pie" "u8 kRunning == 1" "u8 kMenu == 0"
}
