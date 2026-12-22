#!/usr/bin/env bash
# mapa.sh SALIDA INFORME [ANCHOxALTO] — el modo "solo mapa" de la pausa, en una partida libre nueva dirigida en
# vivo por un FIFO (vivo.inc.sh). Cada paso lee el estado del juego (centro, zoom, lo elegido, menú y paneles), lo apunta con BIEN o
# MAL en INFORME y deja fotos en SALIDA:
#   a 20, 70 y 250 % de interfaz: el botón de la pausa se pulsa donde se ve (el juego apunta dónde lo dibuja), entra, Tab sale
#   a 70 %, con la lista AIR DROP abierta: Tab entra y la oculta; WASD y flechas mueven; arrastrar con el ratón mueve; Ctrl+rueda
#   acerca dejando quieto lo que hay bajo el puntero; Ctrl y + -, y las del teclado numérico; los límites de zoom del juego;
#   mantener el clic marca un destino; con el mando: stick izquierdo, gatillos, stick derecho, A mantenida; Escape y B vuelven a
#   la pausa con la lista abierta y lo mismo elegido en el menú
set -euo pipefail
cd "$(dirname "$0")/.."
BASE=$(realpath -m "$1") R=$(realpath -m "$2") RES=${3:-1280x720}
W=${RES%x*} H=${RES#*x}
source scripts/vivo.inc.sh

mantener() { ev "$1 abajo $2"; sleep "$3"; ev "$1 arriba $2"; sleep 0.5; }   # mantener tecla|boton NOMBRE SEGUNDOS
eje() { ev "eje $1 $2"; sleep "$3"; ev "eje $1 0"; sleep 0.6; }
estado() { X=$(lee f32 kMapX) Y=$(lee f32 kMapY) Z=$(lee f32 kMapZoom); }
calc() { awk "BEGIN{print $*}"; }
quieto() { local z=x i; for i in $(seq 40); do sleep 0.5; [ "$(lee f32 kMapZoom)" = "$z" ] && return; z=$(lee f32 kMapZoom); done; }   # hasta que el zoom se para
entra() { local c=$(wc -l < "$E"); "$@"; sleep 0.5; [ "$(registro $c 'mapa: solo mapa')" = 1 ]; }
vuelve() { local c=$(wc -l < "$E"); "$@"; sleep 0.5; [ "$(registro $c 'mapa: vuelta a la pausa')" = 1 ]; }
pellizco() {   # pellizco DESDE HASTA: dos dedos de verdad (1 y 2), como en el teléfono; separación en anchos de pantalla
    local i d; ev "toque abajo 1 $(calc "0.5 - $1") 0.5" "toque abajo 2 $(calc "0.5 + $1") 0.5"
    for i in $(seq 8); do d=$(calc "$1 + ($2 - $1) * $i / 8"); ev "toque mueve 1 $(calc "0.5 - $d") 0.5" "toque mueve 2 $(calc "0.5 + $d") 0.5"; sleep 0.04; done
    sleep 0.3; ev "toque arriba 1 $(calc "0.5 - $2") 0.5" "toque arriba 2 $(calc "0.5 + $2") 0.5"; sleep 1
}
# El zoom mínimo es fijo (FUN_00315ae0); el máximo, a lo más la diagonal x 0,004, y menos si lo pide la altura del terreno
ZMAX=$(calc "sqrt($W*$W + $H*$H) * 0.004") ZMIN=$(calc "sqrt($W*$H) * 8.6364744e-5")

mkdir -p "$(dirname "$BASE")"
partida_libre "$BASE" PB3_RES="$RES"
pausa

# 1. El botón, a cada escala: se pulsa en el centro de donde se dibuja; Tab vuelve.
for s in 20 250 70; do
    ev "interfaz hud $s" "interfaz ayuda $s"; sleep 1
    foto "boton_$s"
    read -r bx by bw bh < <(grep -o 'mapa: botón en [0-9]*,[0-9]* [0-9]*x[0-9]*' "$E" | tail -1 | sed 's/.* en //; s/[,x]/ /g')
    if entra toque "$(calc "($bx + $bw / 2) / $W")" "$(calc "($by + $bh / 2) / $H")"; then r=1; else r=0; fi
    foto "solo_mapa_$s"
    paso "$s %: el clic en el botón ($bx,$by ${bw}x$bh) entra" "= entra $r == 1" "u8 kMenu == 1"
    if vuelve k Tab; then r=1; else r=0; fi
    paso "$s %: Tab vuelve a la pausa" "= vuelve $r == 1" "u8 kMenu == 1"
done

# 2. Con la lista AIR DROP abierta: se oculta, y al volver está igual.
toque $ICONO_AIRDROP
item=$(lee i32 kMenuItem)
if entra k Tab; then r=1; else r=0; fi
paso "Tab entra con la lista abierta: la oculta y el mapa atiende los dedos" "= entra $r == 1" "u8 kListOpen == 0" "u8 kRunning == 1" "u8 kMenu == 1"
foto lista_oculta

# 3. Teclado: D y flecha arriba, mantenidas; la velocidad, 0,9 altos de pantalla por segundo.
estado; x0=$X y0=$Y; v=$(calc "0.9 * $H / $Z")
mantener tecla D 1
estado; paso "D, 1 s: a la derecha, unos $(calc "int($v)")" "= dx $(calc "$X - $x0") > $(calc "$v * 0.6")" "= dx $(calc "$X - $x0") < $(calc "$v * 1.4")" "= dy $(calc "$Y - $y0") == 0"
y0=$Y; mantener tecla Up 0.5
estado; paso "flecha arriba, 0,5 s: hacia arriba" "= dy $(calc "$Y - $y0") < $(calc "-$v * 0.3")"
foto teclado

# 4. Ratón: arrastrar a la izquierda un tercio de la pantalla mueve el mapa con el dedo.
estado; x0=$X
ev "toque abajo 0 0.65 0.4"; for i in $(seq 12); do ev "toque mueve 0 $(calc "0.65 - $i * 0.025") 0.4"; sleep 0.03; done; ev "toque arriba 0 0.35 0.4"; sleep 1.5
estado; paso "arrastrar a la izquierda: el centro va a la derecha" "= dx $(calc "$X - $x0") > $(calc "0.2 * $W / $Z")"
foto arrastre

# 5. Zoom con Ctrl+rueda, centrado en el puntero: lo que hay bajo él no se mueve.
px=0.3 py=0.3; ev "toque mueve 0 $px $py"; sleep 0.3
estado; x0=$X y0=$Y z0=$Z
ev "tecla abajo Left Ctrl"; rueda Up 0.3; rueda Up 1.2; ev "tecla arriba Left Ctrl"; sleep 0.5
estado
wx0=$(calc "$x0 + ($px - 0.5) * $W / $z0") wx1=$(calc "$X + ($px - 0.5) * $W / $Z")
wy0=$(calc "$y0 + ($py - 0.5) * $H / $z0") wy1=$(calc "$Y + ($py - 0.5) * $H / $Z")
paso "Ctrl+rueda arriba x2: acerca (unos x1,56)" "= zoom $(calc "$Z / $z0") > 1.35" "= zoom $(calc "$Z / $z0") < 1.75"
# Sin ancla, ese punto se iría un 10 % de la diagonal; el juego lo deja casi quieto (lee los dedos con retraso y suelta con inercia)
paso "  lo que está bajo el puntero se queda bajo el puntero (a menos del 1,5 % de la diagonal)" "= px $(calc "sqrt((($wx1)-($wx0))^2 + (($wy1)-($wy0))^2) * $Z") < $(calc "0.015 * sqrt($W*$W + $H*$H)")"
foto rueda
z0=$Z; ev "tecla abajo Left Ctrl"; k + 1.2; ev "tecla arriba Left Ctrl"
estado; paso "Ctrl y +: acerca" "= zoom $(calc "$Z / $z0") > 1.15"
z0=$Z; k "Keypad -" 1.2; k "Keypad -" 1.2
estado; paso "- del teclado numérico x2: aleja" "= zoom $(calc "$Z / $z0") < 0.75"
z0=$Z; k "Keypad +" 1.2
estado; paso "+ del teclado numérico: acerca" "= zoom $(calc "$Z / $z0") > 1.15"

# 6. Los límites del juego: con la rueda se llega al mismo sitio que con dos dedos, y de ahí no se pasa.
estado; z0=$Z; pellizco 0.1 0.2
estado; paso "un pellizco de dos dedos acerca (el gesto del teléfono)" "= zoom $(calc "$Z / $z0") > 1.3"
for i in $(seq 20); do rueda Up 0.05; done; quieto
estado; z0=$Z; pellizco 0.1 0.3
estado; paso "20 pasos de rueda: se para en el zoom máximo del juego, que dos dedos no pasan" "= zoom $z0 < $(calc "$ZMAX * 1.001")" "= zoom $Z < $(calc "$z0 * 1.01")"
foto zoom_maximo
for i in $(seq 30); do rueda Down 0.05; done; quieto
estado; paso "30 pasos abajo: se para en el mínimo ($ZMIN)" "= zoom $Z < $(calc "$ZMIN * 1.03")" "= zoom $Z > $(calc "$ZMIN * 0.999")"
foto zoom_minimo
for i in $(seq 9); do rueda Up 0.05; done; quieto
estado; paso "  y 9 pasos arriba acercan en seguida: lo pedido de más no se queda esperando" "= zoom $(calc "$Z / $ZMIN") > 6"

# 7. Marcar un destino: mantener el clic (como mantener el dedo en el teléfono) deja un pin y su ficha.
ev "toque abajo 0 0.62 0.3"; sleep 2.4; ev "toque arriba 0 0.62 0.3"; sleep 1.2
paso "mantener el clic marca un destino" "i32 kMapPin != 0"
foto destino

# 8. Mando: stick izquierdo mueve; gatillo derecho acerca y el izquierdo aleja; stick derecho arriba acerca.
estado; x0=$X
eje leftx 0.9 0.8
estado; paso "stick izquierdo a la derecha: el centro va a la derecha" "= dx $(calc "$X - $x0") > $(calc "0.3 * $H / $Z")"
z0=$Z; eje righttrigger 1 0.6
estado; paso "gatillo derecho: acerca" "= zoom $(calc "$Z / $z0") > 1.6"
z0=$Z; eje lefttrigger 1 0.6
estado; paso "gatillo izquierdo: aleja" "= zoom $(calc "$Z / $z0") < 0.6"
z0=$Z; eje righty -0.9 0.5
estado; paso "stick derecho arriba: acerca" "= zoom $(calc "$Z / $z0") > 1.3"
foto mando
ev "toque abajo 0 0.9 0.15"; sleep 0.1; ev "toque arriba 0 0.9 0.15"; sleep 1   # un clic corto en el mapa: quita la ficha
eje leftx -0.9 0.4
mantener boton a 2.4
paso "A mantenida marca un destino en el centro" "i32 kMapPin != 0"
foto destino_mando

# 9. Volver: Escape y, después de entrar con Y, B. La pausa sigue igual: la lista abierta y el mismo elemento elegido.
if vuelve k Escape 1; then r=1; else r=0; fi
paso "Escape vuelve a la pausa, con la lista abierta" "= vuelve $r == 1" "u8 kMenu == 1" "u8 kListOpen == 1" "u8 kRunning == 0" "i32 kMenuItem == $item"
foto vuelta
if entra b y; then r=1; else r=0; fi
paso "Y del mando entra" "= entra $r == 1" "u8 kListOpen == 0"
if vuelve b b 1; then r=1; else r=0; fi
paso "B vuelve, con la lista abierta" "= vuelve $r == 1" "u8 kMenu == 1" "u8 kListOpen == 1"
k Escape 1; k Escape 1.5
paso "Escape cierra la lista y luego la pausa" "u8 kListOpen == 0" "u8 kMenu == 0"

echo "fallos: $fallos" | tee -a "$R"
[ $fallos = 0 ]
