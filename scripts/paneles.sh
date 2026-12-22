#!/usr/bin/env bash
# paneles.sh SALIDA INFORME — pre-M9: los paneles que se abren encima de la pausa o del juego, con rueda, teclas y mando.
# Partida libre nueva (como scripts/guiones/entrada.txt), dirigida en vivo por un FIFO: hace falta esperar a cada estado y repetir
# hasta que el holograma del AIR DROP cae en un sitio válido. Cada paso lee el estado del juego y escribe BIEN o MAL en INFORME.
#   lista AIR DROP: rueda (en el centro y sobre el puntero), flechas, Enter, Escape; con el mando: cruceta, A, B
#   panel de colocación: Escape, clic derecho y B cancelan; E, clic izquierdo y A piden (con el ratón capturado)
#   lista BUY AMMO: cruceta y A compran (la munición sube), rueda; chat: B lo cierra sin cerrar la pausa
# BUY AMMO solo sale en la campaña: esa parte abre otra vez el juego con una COPIA de la partida de CAMPANA (opcional: una
# carpeta con data/ y ext/ que no sea la de verdad, ~/.local/share/payback3); sin ella, se apunta como saltada.
# Los iconos de la pausa solo se tocan (no tienen tecla): se tocan en su sitio a 1280x720, la resolución de m4_run.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
BASE=$(realpath -m "$1") R=$(realpath -m "$2") CAMPANA=${3:-}
source scripts/vivo.inc.sh

partida_libre "$BASE"

# 1. Lista AIR DROP: rueda, teclas, Escape.
pausa; toque $ICONO_AIRDROP
paso "AIR DROP abierta" "u8 kMenu == 1" "u8 kListOpen == 1" "f32 kListPos == 0"
m=$(lee i32 kMenuScroll); c=$(wc -l < "$E")
rueda Down; rueda Down 1
# 40 dp = 80 px por paso; el juego empieza a seguir el dedo un poco tarde y suelta con algo de inercia: de 55 a 85 px por paso
paso "2 pasos de rueda abajo: baja la lista unos 160 px, no el menú" "f32 kListPos < -120" "f32 kListPos > -200" "i32 kMenuScroll == $m" "i32 kMenuItem == 1"
paso "  arrastre desde el centro de la lista" "= arrastres $(registro $c 'rueda: arrastre de -80 px desde .*(centro)') == 2"
ev "toque mueve 0 0.4 0.8"; sleep 0.5; c=$(wc -l < "$E"); m=$(lee i32 kMenuScroll); p=$(lee f32 kListPos)
rueda Up 1
paso "rueda arriba con el puntero sobre la lista: sube unos 80 px" "f32 kListPos > $(awk -v p="$p" 'BEGIN{print p + 40}')" "i32 kMenuScroll == $m"
paso "  arrastre desde el puntero" "= arrastres $(registro $c 'rueda: arrastre de 80 px desde .*(puntero)') == 1"
foto airdrop_rueda
k Down; k Down; k Down
foto airdrop_marca
paso "3 flechas abajo: la pausa sigue en RESUME y la lista abierta" "i32 kMenuItem == 1" "u8 kListOpen == 1"
k Escape 1
paso "Escape cierra la lista y no la pausa" "u8 kListOpen == 0" "u8 kMenu == 1"

# 2. Elegir con Enter; el panel de colocación: Escape cancela sin abrir la pausa.
toque $ICONO_AIRDROP; c=$(wc -l < "$E")
k Down; k Down; k Down; k Return 2
paso "Enter elige la tercera fila (AIR DROP en colocación)" "u8 kMenu == 0" "i32 kAirDrop > 0" "= registro $(registro $c 'lista: fila 2 elegida con teclas') == 1"
foto colocacion
k Escape 1.5
paso "Escape cancela la colocación y no abre la pausa" "i32 kAirDrop == 0" "u8 kMenu == 0"

# 3. Con el mando: cruceta, A elige; B cancela. Después clic derecho.
pausa; toque $ICONO_AIRDROP
b dpdown; b dpdown; b a 2
paso "cruceta y A eligen la segunda fila" "u8 kMenu == 0" "i32 kAirDrop > 0"
b b 1.5
paso "B cancela" "i32 kAirDrop == 0" "u8 kMenu == 0"
pausa; toque $ICONO_AIRDROP; k Down; k Return 2
k "Mouse Right" 1.5
paso "clic derecho (ratón capturado) cancela" "i32 kAirDrop == 0" "u8 kMenu == 0"

# 4. Pedirlo: se gira la cámara hasta que el holograma cae en un sitio válido; E (y en otra vuelta, el clic izquierdo) lo pide.
pedir() {   # pedir TECLA|BOTON NOMBRE
    pausa; toque $ICONO_AIRDROP; k Down; k Return 2
    for i in $(seq 12); do cumple "$(lee u8 kAirDropOk)" == 1 && break; ev "raton 480 0"; sleep 0.6; done
    foto "valido_$2"
    if [ "$1" = boton ]; then b "$2" 2; else k "$2" 2; fi
    paso "$2 pide el AIR DROP en un sitio válido" "i32 kAirDrop == 0" "i32 kAirDropFlight != 0" "u8 kMenu == 0"
    hasta 60 "i32 kAirDropFlight == 0" || true
}
pedir tecla E
foto pedido
pedir tecla "Mouse Left"
pedir boton a

# 5. BUY AMMO con el mando, en la campaña: la escopeta (tercera fila) sube; la rueda; B cierra la lista y luego el chat.
cerrar
real=" $(realpath -m ~/.local/share/payback3) "   # las partidas de verdad: nunca
if [ ! -d "$CAMPANA/data" ] || [[ "$real" == *" $(realpath "$CAMPANA") "* ]]; then
    echo "SALTADO BUY AMMO: hace falta una copia de una partida de la campaña (tercer argumento)" | tee -a "$R"
    echo "fallos: $fallos" | tee -a "$R"; [ $fallos = 0 ]; exit
fi
rm -rf "$BASE-copia"; cp -a "$CAMPANA" "$BASE-copia"   # el juego guarda al salir: nunca sobre la partida original
abrir "$BASE-campana" PB3_KEEP=1 PB3_DATA="$BASE-copia/data" PB3_EXT="$BASE-copia/ext"
esp u8 kMenu == 1 150; listo 30
for i in 1 2 3 4 5 6; do k Return 2; [ "$(lee u8 kMenu)" = 0 ] && break; done   # CONTINUE
esp u8 kMenu == 0 90; sleep 3
pausa; foto pausa_municion; toque $ICONO_MUNICION
paso "BUY AMMO abierta" "u8 kListOpen == 1"
municion() { ev hud; sleep 0.5; grep '^  municion' "$E" | tail -1 | awk '{for (i = 2; i <= NF; i++) s += $i; print s}'; }   # de todos los huecos
antes=$(municion)
b dpdown; b dpdown; b dpdown; b a 1.5
despues=$(municion)
paso "cruceta y A compran munición de escopeta" "= municion $despues > ${antes:-0}" "u8 kListOpen == 1" "u8 kMenu == 1"
rueda Down 1
paso "rueda abajo en BUY AMMO" "f32 kListPos < -10"
b b 1
paso "B cierra BUY AMMO y no la pausa" "u8 kListOpen == 0" "u8 kMenu == 1"
toque $ICONO_CHAT
paso "chat abierto" "u8 kChatOpen == 1"
b b 1
paso "B cierra el chat y no la pausa" "u8 kChatOpen == 0" "u8 kMenu == 1"
b b 1.5
paso "B, otra vez: cierra la pausa" "u8 kMenu == 0"

echo "fallos: $fallos" | tee -a "$R"
[ $fallos = 0 ]
