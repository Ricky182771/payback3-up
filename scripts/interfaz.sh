#!/usr/bin/env bash
# interfaz.sh SALIDA INFORME coche|helicoptero [ANCHOxALTO] — tamaños de [interfaz]: en partida libre y a cada escala, hace clic
# donde se ven los botones y el minimapa y comprueba el efecto; después, el HUD mínimo. Deja una foto de cada estado.
# PB3_INTERFAZ_INICIO puede indicar un guion que deje al jugador al volante del vehículo de prueba.
set -euo pipefail
cd "$(dirname "$0")/.."
O=$1 R=$2 V=$3 RES=${4:-1280x720}
case $V in coche) N=5 M="vehículo";; helicoptero) N=11 M="aeronave";; *) exit 2;; esac
mkdir -p "$(dirname "$O")"; G="$O.txt"
toca() { echo "$1 toque abajo 0 @$2"; awk "BEGIN{print $1+0.12, \"toque arriba 0 @$2\"}"; }
tecla() { echo "$1 tecla abajo $2"; awk "BEGIN{print $1+0.1, \"tecla arriba $2\"}"; }
{
  if [[ -n "${PB3_INTERFAZ_INICIO:-}" ]]; then
    cat -- "$PB3_INTERFAZ_INICIO"
  else
    # De los menús a la partida, como en entrada.txt pero con este vehículo.
    sed '/espera u8 kRunning == 1 60/q; s/pon kMenuItem 11/pon kMenuItem '$N'/; s/boton \(abajo\|arriba\) a\( \|$\)/tecla \1 Return\2/' scripts/guiones/entrada.txt
  fi
  echo "13 hud"   # el panel de ayuda ya se ha quitado solo
  echo "13.1 espera u8 kRunning == 1 5"
  for s in 70 20 100 250; do
    for x in hud ayuda minimapa; do echo "0 interfaz $x $s"; done
    echo "0.5 foto ${s}_vehiculo"
    tecla 1.5 F1; echo "2.2 foto ${s}_ayuda"; tecla 3.2 F1
    toca 4.5 asiento; echo "7 hud"; echo "7.2 foto ${s}_pasajero"
    toca 8.2 asiento; echo "10.5 hud"
    toca 10.7 entrar; echo "14 hud"; echo "14.2 foto ${s}_a_pie"
    # En campaña se vuelve al tamaño habitual para reentrar con E. La prueba del minimapa conserva el 250 %.
    if [[ -n "${PB3_INTERFAZ_INICIO:-}" && "$s" == 250 ]]; then
      for x in hud ayuda minimapa; do echo "14.5 interfaz $x 70"; done
      tecla 15.2 E
      for x in hud ayuda minimapa; do echo "18 interfaz $x $s"; done
    else
      tecla 15.2 E
    fi
    echo "19.5 hud"
    toca 19.7 minimapa; echo "20 espera u8 kMenu == 1 5"
    echo "0 espera i32 kMenuAnim == 256 10"; tecla 0.5 Escape; echo "0.7 espera u8 kMenu == 0 10"; echo "0 espera u8 kRunning == 1 10"
  done
  for x in hud ayuda minimapa; do echo "0 interfaz $x 70"; done
  echo "0.5 foto normal"   # y deja apuntado dónde está cada botón
  echo "1.5 interfaz minimo 1"; echo "2 foto minimo"
  toca 3 entrar; echo "6 hud"                       # ese botón ya no se ve: el clic no hace nada
  tecla 6.2 X; echo "8.5 hud"; echo "8.7 foto minimo_pasajero"; tecla 9.7 X; echo "12 hud"
  echo "12.2 fin"
} > "$G"
scripts/m4_run.sh "$O" 600 PB3_INPUT_PLAY="$G" PB3_NOTRACE=1 PB3_SHOT_EVERY=100000 PB3_PRESENT=mailbox PB3_RES="$RES" > /dev/null
if grep ERROR "$O/stderr.txt"; then exit 1; fi
H=$(grep -o 'guion\] hud modo: [^,]*' "$O/stderr.txt" | sed 's/.*modo: //' | paste -sd'|')
{ echo "$V, $RES. Modo tras cada clic, a 70, 20, 100 y 250 % (asiento, asiento, salir) y volver con la tecla; HUD mínimo:"
  if [[ -n "${PB3_INTERFAZ_INICIO:-}" ]]; then echo "En campaña, la reentrada con E se comprueba a 70 % en la ronda de 250 %."; fi
  echo "$H"
  grep -oE "(toque en|tamaños:).*" "$O/stderr.txt" | uniq; } | tee "$R"
E="$M|"; for s in 1 2 3 4; do E+="a pie|$M|a pie|$M|"; done; E+="$M|a pie|$M"   # como pasajero, el modo es "a pie"
[ "$H" = "$E" ] || { echo "ERROR: se esperaba $E"; exit 1; }
echo "interfaz ($V, $RES): correcta" | tee -a "$R"
