#!/usr/bin/env bash
# m6_calidad.sh SALIDA EVIDENCIA — M6: cuánto cambia la imagen de la misión con BC7. Dos ejecuciones no se pueden comparar
# (la simulación no es determinista: 13-20 dB entre dos del mismo modo), así que se cambia el contenido de las texturas con
# la partida en el modo foto (runtime/android/vk_tex.inc, PB3_TEX_AB) y se fotografía la misma escena. Capturas: solo en EVIDENCIA.
set -euo pipefail
cd "$(dirname "$0")/.."
O=$1 E=$2; mkdir -p "$E"
PB3_EVID="${PB3_EVID:-m6}" PB3_HUD=0 scripts/m4_run.sh "$O" 600 PB3_INPUT_PLAY=scripts/guiones/calidad_bc7.txt PB3_NOTRACE=1 PB3_SHOT_EVERY=100000 \
  PB3_PRESENT=mailbox PB3_TEXTURAS=rgba8 PB3_TEX_AB="${CONTROL:-1}"   # CONTROL=2: colores invertidos
grep "regiones cambiadas" "$O/stderr.txt"
m() {   # m FILTRO A B [ANTES,]: el valor global; a 1/8 se quita el baile de subpíxel y quedan el color y el brillo
  ffmpeg -hide_banner -nostdin -i "$O/foto_$2.png" -i "$O/foto_$3.png" -lavfi "[0]${4:-}format=gbrp[a];[1]${4:-}format=gbrp[b];[a][b]$1" -f null - 2>&1 |
    sed -nE 's/.*(average|All):([0-9.a-z]+).*/\2/p'
}
{ echo "| escena | comparación | PSNR RGB (dB) | SSIM | PSNR a 1/8 (dB) |"; echo "|---|---|---|---|---|"
  for s in salida camion lejos; do
    for p in "a1 a2 ASTC,_dos_fotos_seguidas" "a1 a3 **ruido:_ASTC_antes_y_después**" "b1 b2 BC7,_dos_fotos_seguidas" "a1 b1 **ASTC_y_BC7**"; do
      read -r x y t <<< "$p"; echo "| $s | ${t//_/ } | $(m psnr ${s}_$x ${s}_$y) | $(m ssim ${s}_$x ${s}_$y) | $(m psnr ${s}_$x ${s}_$y scale=160:90:flags=area,) |"
    done
    cp "$O/foto_${s}"_{a1,b1}.png "$E/"
    # Diferencia absoluta por 8: negro = igual.
    magick "$O/foto_${s}_a1.png" "$O/foto_${s}_b1.png" -compose difference -composite -alpha off -evaluate multiply 8 "$E/${s}_diferencia_x8.png"
  done; } | tee "$E/calidad.md"
# Con CONTROL=2 el cambio tiene que saltar a la vista en todas; si no, las fotos no enseñan las texturas y la medida no vale.
# Sin él, BC7 no puede parecerse al ASTC menos que otra foto del mismo ASTC. De media: al volver a entrar todo se mueve menos
# de un píxel, y ese ruido va de 22 a 29 dB según la escena y la vez.
awk -F'|' -v c="${CONTROL:-1}" '/ruido/{r+=$4} /\*\*ASTC y BC7/{n++; b+=$4; if($4>20)alto=1}
  END{printf "media: ruido %.1f dB, ASTC y BC7 %.1f dB\n", r/3, b/3; if(n!=3 || (c==2 ? alto : b/3<r/3-2)){print "la comparación no es válida"; exit 1}}' "$E/calidad.md"
