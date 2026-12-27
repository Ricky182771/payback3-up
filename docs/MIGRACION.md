# Pasar el port a otra versión del juego

```
scripts/migrar.sh CARPETA_DE_LOS_APK/     # la carpeta con los APK, o un solo APK con todo dentro
```

Hace todo lo de abajo y se puede repetir: se salta lo que ya está. Termina en uno de estos tres puntos:

- **0**: la versión nueva está compilada y ha pasado la escalera de validación.
- **3**: hay cosas que resolver a mano (paso 4). Se arreglan y se repite la misma orden.
- **otro**: ha fallado una fase; el mensaje dice cuál. Los registros están en `$ANALYSIS/evidencia/m7/migracion/X.Y.Z/`.

Hace falta tener otra versión con target y análisis (`generated/<vieja>/functions.json`): de ella se parte (`--desde=`).
Indica en `APKS_VIEJO` la carpeta de APK de la versión anterior para la prueba de instalación limpia del paquete.

## 1. Dónde está cada cosa

| Qué | Dónde | ¿git? |
|---|---|---|
| Lo que depende de la versión: direcciones, offsets, enganches, frases, valores de Java, funciones calientes | `targets/X.Y.Z.toml` | sí |
| Lo que se resolvió a mano y por qué | `targets/X.Y.Z.manual.toml` | sí |
| Cabecera, enganches y código C++ recompilado | `generated/X.Y.Z/` | no |
| Programas | `build-X.Y.Z/` | no |
| APK extraídos, Java, proyecto de Ghidra, assets descomprimidos | `$ANALYSIS/X.Y.Z/` | no |

El código del port nunca lleva una dirección: usa `g::kMenu`, que sale de `target.hpp`. `tests/test_target.py` falla si alguien
escribe una. **La única versión admitida es la 3.0.6**: el paquete solo lleva `targets/3.0.6.meta`. Los TOML anteriores son la base
de `migrar.sh` y no se mantienen. Para añadir un dato nuevo se busca en el desensamblado de esa versión, se pide su nombre y se pega en su TOML:

```
TARGET=3.0.6; source scripts/env.sh
python3 -I tools/py/target.py sitio "$GAME_SO" "$GEN" DIRECCION_HEX   # un dato: ['0x1f0:abc...#3', ...]
python3 -I tools/py/target.py sitio "$GAME_SO" "$GEN" INSTRUCCION_HEX # una instrucción: 0x31c4:abc...@4:def...
```

## 2. Qué hace `migrar.sh`

1. Comprueba `SHA256SUMS`, el paquete y la versión, y extrae los APK.
2. Descomprime los LZMA con liblzma (la referencia de los tests) y pasa el Java por jadx.
3. Analiza el `.so` con Ghidra, reconcilia las funciones y mide la cobertura del recompilador.
4. Compara imports y assets con la versión anterior.
5. Empareja las funciones de las dos versiones y lleva cada entrada del TOML a la nueva (`tools/py/migrar.py`).
6. Resuelve el TOML nuevo **sin caché** sobre su propio `.so`: si una firma no encuentra lo suyo, falla.
7. Compila y pasa la escalera (`scripts/reproduce.sh`).

## 3. Si falla antes de emparejar

- **Instrucciones sin traducir.** `generated/X.Y.Z/coverage.md` dice cuáles. Se añaden en `tools/recomp/translate.cpp`; el fuzz
  del paso 4 de `reproduce.sh` las contrasta después con Unicorn sin hacer nada más.
- **Imports nuevos** (`imports.txt`). Si ninguno tiene shim, el juego para al llamarlo con su nombre. Se añade en
  `runtime/shims.cpp` o `libc_host.cpp`. Antes, mirar cómo lo usa: un `sscanf` con dos formatos fijos no necesita un `scanf` entero.
- **Métodos nativos de Java nuevos** (`imports.txt`). Los llama `PaybackActivity`, y aquí no hay Java: hay que mirar en el Java de
  jadx cuándo lo hace y qué cambia en el juego, y si importa, llamarlos en `runtime/android/driver.cpp` (como `GAME_SetInFront`, 3.0.5).
- **Métodos de Java que devuelven texto** (`ANDROID_getCountry`, 3.0.5). `[java.valores]` solo lleva números: los textos van en
  `runtime/android/jni.cpp`. Uno con el mismo código que otro ya resuelto se da por resuelto, pero hay que añadirlo allí igual.
- **Un formato de asset nuevo** (`assets.txt`, "FORMATO" o "formatos nuevos"). Si es `.amct`, afecta a `tools/bc7/amct.cpp`.

## 4. Lo pendiente de revisar

**Primero, mejorar la firma; la dirección a mano, solo si no hay otra forma.** Una firma que da más de un resultado es un fallo, nunca
una respuesta. Lo que `migrar.py` ya sabe resolver, por orden:

1. La instrucción emparejada dentro de su función, si tres de cada cuatro de alrededor siguen igual.
2. Una llamada con los argumentos en otro orden: es la k-ésima de n a la misma función en las dos versiones.
3. Una función partida o unida a otra: se alinea todo el código entre las dos funciones iguales más cercanas.
4. Un bloque movido: 8 o más instrucciones iguales y seguidas que salen una sola vez.
5. El mismo bloque con otros registros: 16 o más, si el cambio es uno a uno. Sale un `AVISO`: **los registros que lee o escribe la función
   del enganche tienen que salir de `[campos]`**, no estar escritos en `input.cpp`. De la 3.0.4 a la 3.0.5 se intercambiaron w21 y w22.

Si una referencia no se distingue de otra (dos bucles casi iguales), se busca una que sí y se cuenta desde ella:

```toml
[campos.kListRegA]          # el registro rm de la instrucción que va 4 antes de list_row_a; también .rd y .rn
refs = ["0xac8:32451286409b5934@4:98a41200a80e35bb-4.rm"]
```

Si la firma enmascarada de una función se repite, el generador añade un hash de sus bytes completos
cuando este identifica un solo cuerpo. Para un bloque separado de su función durante el análisis, el
migrador puede buscar las 17 instrucciones del entorno en el binario entero y exige una sola coincidencia en cada versión.
Cuando discrepan las referencias inferidas a un dato, se pueden recuperar al menos dos referencias declaradas
en funciones distintas si ambas apuntan al mismo dato nuevo.

Al cambiar estas reglas, repetir una migración ya hecha (3.0.2 → 3.0.4) sin su `.manual.toml`: todo lo que resuelva tiene que
coincidir con el TOML que ya se validó.

`generated/X.Y.Z/revision.tsv` tiene una línea por entrada, con el motivo y las candidatas. Cada una se resuelve en
`targets/X.Y.Z.manual.toml`:

```toml
[enganches.load]
addr = 0x2ea1cc
motivo = "la función se partió en dos; es la misma llamada, con los mismos datos alrededor"

[campos.kReleaseA]          # un campo o una constante: su valor y las instrucciones que lo llevan
valor = 1
sitios = [0x253704]

[java."GMS_getFoo ()I"]     # un método de PaybackActivity: lo que devuelve recién creada
valor = -1

[revision]
minutos = 10                # para saber cuánto cuesta cada migración
```

La tabla opcional `[renombrar_enganches]` cambia el nombre de un enganche en el TOML generado.
Usa el mismo nombre en el runtime. El nombre se cambia después de resolver su firma.

Con esa dirección, `migrar.py` escribe las firmas de la versión nueva. Qué mirar en cada caso:

| Clase | Motivo habitual | Qué hacer |
|---|---|---|
| `functions` | "función sin pareja" | Ver las candidatas. La buena llama a las mismas funciones y usa los mismos textos. Comprobar los argumentos |
| `datos` | "las referencias no coinciden" | Los datos vecinos se suelen mover lo mismo: sumar ese desplazamiento y comprobar que esa dirección se usa igual |
| `campos` | "contexto bajo" | Buscar en la función emparejada la instrucción equivalente. **Leer el número nuevo**, no copiar el viejo: la estructura puede haber crecido |
| `puntos`, `enganches` | "la instrucción no tiene pareja", "su patrón sale N veces", "contexto bajo" | Buscar la llamada o los datos de alrededor. En un enganche, además, que los registros que usa su función en `tools/run/input.cpp` sigan llevando lo mismo |
| `frases` | "ya no está el texto" | Elegir la candidata, y si el sentido ha cambiado, cambiar también el texto del port en `tools/run/hud.inc` |
| `garantias` | "la función es otra" | Algo que el port copia del juego puede haber cambiado (la nota dice qué). Si sigue igual: `[garantias.X]` con su `motivo` |
| `java` | "método nuevo o con otro código" | Leerlo en el Java de jadx y poner lo que devuelve al arrancar, sin conexión ni cuenta |

Una función caliente sin pareja no es un pendiente: solo se compila a `-O1`. Se recupera midiendo otra vez (paso 6).

## 5. Validar

`reproduce.sh` para en el primer fallo. Lo que comprueba, en orden: fuzz de las instrucciones contra Unicorn, LZMA y Opus contra
el ARM original, constructores y `JNI_OnLoad` contra Unicorn, el arranque hasta `vkCreateInstance` (contra el teléfono, si está
conectado), la primera misión con las capas de validación de Vulkan, guardar y cargar, abrir la partida que dejó la versión
anterior, y la entrada completa (`scripts/entrada.sh`: menús, aeronave, pasajero, a pie, armas, mapa, opciones y modo de ventana)
y los tamaños de la interfaz (`scripts/interfaz.sh`: que el clic caiga donde se ve cada botón).

Los guiones usan nombres (`espera u8 kMenu == 1`). Si uno se queda esperando, suele ser que un menú ha cambiado de sitio:
`build-X.Y.Z/m5/<prueba>/` tiene las capturas.

Lo que ningún guion ve y hay que probar a mano con `scripts/jugar.sh`: la captura del ratón, reasignar teclas, el mando y cómo
suena el juego.

## 6. Funciones calientes

```
TARGET=X.Y.Z scripts/contar.sh
```

Compila una variante que cuenta llamadas, juega la primera misión dos veces (con la caché vacía y con ella hecha) y reescribe
`[[hot.fn]]`. Después, `reproduce.sh` otra vez. Las dos hacen falta: con la caché hecha el juego no pasa por las funciones que
generan mips y carreteras, se quedan en `-O1` y la primera carga tarda 20 s más.

## 7. Abrir una versión

`scripts/jugar.sh [carpeta o .so]` elige el programa por el sha256 del `.so`, o por `juego.version` de `port.toml`. Si no hay
target para ese `.so` lo dice y enumera las versiones que sí. El programa también lo comprueba al arrancar, así que no hay forma
de abrir una versión con las direcciones de otra.
