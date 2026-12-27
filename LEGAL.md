# Aviso legal

**Payback 3 UP (Unofficial Port)** (paquete `payback3-up`) es un proyecto no oficial para jugar en PC a Payback 3, un juego de Apex Designs Games LLP para
Android. No está relacionado con Apex Designs ni tiene su aprobación. "Payback" y el juego son de sus autores.

El port ejecuta solo la biblioteca nativa (`libpayback3.so`) de la copia que aporta cada usuario. La capa Java de Android no se
ejecuta, y eso incluye los servicios de Google Play, su comprobación de licencia, los anuncios y la tienda. Usa este proyecto solo
con una copia obtenida legítimamente de Google Play.

## Qué hay en el paquete y qué no

- El repositorio y el paquete **no contienen nada del juego**: ni el APK, ni sus gráficos, sonidos o textos, ni su código (ni en ARM ni
  traducido). Cada versión del paquete se comprueba con `scripts/auditar_paquete.sh`, que busca en todos sus ficheros
  cualquier fichero o trozo de 16 bytes o más de los ficheros del juego.
- Lleva el programa que traduce el código del juego a x86-64 (el recompilador), el entorno que lo ejecuta (el runtime),
  y unos **metadatos** de la versión admitida: direcciones y tamaños de las funciones del juego, destinos de saltos y la
  huella sha256 de su código, para reconocerlo. Son datos sobre el juego, no partes de él: la auditoría comprueba además
  que no comparten con su código ninguna secuencia de más de 12 bytes (`tools/py/meta.py auditar`).
- Lleva componentes de terceros con licencias libres; están en `THIRD_PARTY.md` y en `/usr/share/licenses/payback3-up/`.

## Qué pone cada uno

- **Tu copia del juego.** El port solo funciona con el APK del juego **que ya tienes**: lo sacas de tu teléfono, donde lo
  instalaste desde Play Store (README, "Getting the game files"). Sin él no hace nada. No descargues el APK de otras webs.
- **El trabajo de preparación se hace en tu equipo**: la extracción de los gráficos, la traducción del código y la
  conversión de las texturas se hacen localmente, para tu uso, y quedan en tu carpeta personal
  (`~/.local/share/payback3`, `~/.cache/payback3`). No compartas esas carpetas: son el juego.
- **Partidas**: se guardan en `~/.local/share/payback3/partidas`; son tuyas.

## Lo que no hace

- No se conecta a ningún servidor, ni a los del juego ni a otros: no hay anuncios, ni compras, ni tablas de puntuación
  en línea.
- No concede compras ni contenido de pago: las compras dentro del juego no funcionan en PC.

## Sin garantía

Se ofrece tal cual, sin garantía de ningún tipo. Úsalo bajo tu responsabilidad.
