"""explica.py W RPM — M8 5: clasifica los trozos que el paquete comparte con el juego y escribe el informe (scripts/auditar_paquete.sh).

Un fragmento (trozo distinto de 16 bytes o más) queda explicado si cumple una de estas reglas, que se prueban en orden:
  R1 relleno o espacios: el 75 % o más es un mismo byte, o la mitad o más son espacios;
  R2 tabla genérica: progresión de enteros de 1, 2, 4 u 8 bytes (en los dos órdenes de bytes) con diferencia constante o casi
     (la expansión de 5 a 8 bits: 00 08 10 18 21...), creciente a pasos de 1 a 4, de floats (1.0 2.0 3.0...), menos de 32
     bytes de enteros de 32 bits menores que 256 (0, 3, 6, 1...) o menos de 24 de enteros menores que 2^20 o -1;
  R3 está en una REFERENCIA independiente del juego (la unión de lo encontrado cubre todo salvo 8 bytes como mucho, que son
     contexto vecino): bibliotecas aarch64 del NDK, bibliotecas de Fedora (incluidas las capas de validación de Vulkan, con su
     SPIR-V), fuentes de terceros y sus objetos compilados, textos de licencia e iconos SVG del sistema;
  R4 está en el código del port (git, y sus literales ya decodificados) y el trozo del juego es CÓDIGO (un .so, los splits de
     arm64 o el C++ generado): nombres de interfaces y las plantillas del recompilador. Contra assets y base.apk el código del
     port NO explica nada (así se encontró el texto del tutorial que el port había copiado en M5);
  R5 son números (direcciones en hexadecimal o decimal y separadores) y el trozo del juego es el C++ generado: los metadatos,
     que se auditan aparte (meta.py auditar, N = 12);
  R6 cabeceras ELF: en los primeros 4 KB de un ELF del paquete y de un .so del juego;
  R7 declaraciones estándar de SPIR-V (cabecera, tipos, decoraciones, constantes; ninguna instrucción de cálculo), y en
     trozos de menos de 32 bytes también la estructura de control (etiquetas, saltos, merge, load/store, return), y en los de
     menos de 24 bytes entre shaders, operandos solos (ID de 16 bits que numera el compilador);
  R8 código, CFI o stubs PLT AArch64 de menos de 64 bytes (16 instrucciones) entre libbionic.so (compilada aquí desde AOSP) y
     el .text, .eh_frame o .plt de un .so de los APK: modismos del compilador. Calibración en cada pasada contra
     libc++_shared.so del NDK. También menos de 32 bytes de cualquier ELF en un .gcc_except_table (cabeceras LSDA);
  R9 lista de identificadores (sin espacios): cada nombre completo existe fuera del juego; o existe en el código del port o
     en targets/<versión>.toml porque es la INTERFAZ del juego que el runtime implementa (métodos Java nativos, sus firmas,
     el nombre del .so). Esta segunda clase se lista aparte, con los nombres.
Lo demás es SIN EXPLICAR (sin_explicar.tsv) y la auditoría falla.
"""
import collections
import hashlib
import os
import re
import struct
import sys

w, rpm = sys.argv[1:]
lee = lambda f: [l.rstrip("\n") for l in open(f"{w}/{f}") if l.strip()]
paquete, juego, compilado, ref = lee("paquete.lst"), lee("juego.lst"), lee("compilado.lst"), lee("referencia.lst")
rel = lambda p: p.split("/rpm/", 1)[-1]
es_codigo = lambda g: g.endswith((".apk", ".so")) and ("arm64_v8a" in g or g.endswith(".so")) or "/recomp/all/" in g
RAIZ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))) + "/"
es_git = lambda r: r.startswith(RAIZ) and "/build-" not in r and "/third_party/" not in r and "/bc7/mesa/" not in r or r.endswith("literales.bin")   # build-*: objetos de terceros
SOS = [(open(f, "rb").read(), [tuple(int(x) if x.isdigit() else x for x in l.split()) for l in open(f + ".secciones")])
       for f in lee("sos.lst")]   # los .so de los APK, con sus secciones


def sha(p):
    with open(p, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def r1_relleno(b):
    return collections.Counter(b).most_common(1)[0][1] >= 0.75 * len(b) or sum(c in b" \t\r\n" for c in b) >= 0.5 * len(b)


def r2_tabla(b):
    c = b.strip(b"\0")   # los ceros de los bordes son el relleno de alrededor de la tabla
    return r2_tabla_(b) or len(c) >= 8 and r2_tabla_(c)


def r2_tabla_(b):
    for k, fmt in ((1, "B"), (2, "H"), (4, "I"), (8, "Q"), (4, "f"), (8, "d")):
        for orden in "<>":
            for a in range(k):
                n = (len(b) - a) // k
                if n < 4:
                    continue
                v = struct.unpack(f"{orden}{n}{fmt}", b[a:a + n * k])
                if fmt in "fd":
                    if orden == "<" and all(abs(x) < 1e30 for x in v):
                        d = [round(v[i + 1] - v[i], 6) for i in range(n - 1)]
                        if d[0] != 0 and collections.Counter(d).most_common(1)[0][1] >= 0.9 * len(d):
                            return True
                    continue
                d = [(v[i + 1] - v[i]) % (1 << 8 * k) for i in range(n - 1)]
                c = collections.Counter(d)
                if c.most_common(1)[0][1] >= 0.9 * len(d):
                    return True
                dos = c.most_common(2)   # casi constante: dos diferencias seguidas (redondeos de una escala)
                if len(dos) == 2 and abs(dos[0][0] - dos[1][0]) == 1 and dos[0][1] + dos[1][1] >= 0.95 * len(d) and dos[0][0] > 1:
                    return True
                if n >= 6 and sum(1 <= x <= 4 for x in d) >= 0.9 * len(d):   # creciente a pasos cortos: listas ordenadas
                    return True
                if k == 4 and len(b) < 32 and all(x < 256 for x in v):
                    return True
                if k == 4 and orden == "<" and len(b) < 24 and 0xffffffff in v and all(x < 1 << 20 or x == 0xffffffff for x in v):
                    return True   # -1 y enteros pequeños: entradas de relocación, cabeceras
    return False


NUMEROS = re.compile(rb"[0-9a-fA-Fx \t\n,.:;|]+")


def r5_numeros(b, g):
    return "/recomp/all/" in g and NUMEROS.fullmatch(b) is not None


def r6_cabecera_elf(b, p, pp):
    if pp >= 4096 or open(p, "rb").read(4) != b"\x7fELF":
        return False
    return any(0 <= so.find(b) < 4096 for so, _ in SOS)


SPIRV_DECL = {3, 4, 5, 6, 10, 11, 14, 15, 16, 17, *range(19, 40), 41, 42, 43, 44, 46, 48, 49, 50, 51, 59, 71, 72, 331, 332}


# ...y su estructura de control, que también sale igual: solo en trozos cortos (< 32 B), sin ninguna operación de cálculo.
SPIRV_ESTRUCTURA = {54, 55, 56, 57, 61, 62, 65, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255}


def r7_spirv(b, g):
    for a in range(4):
        wds = struct.unpack(f"<{(len(b) - a) // 4}I", b[a:a + (len(b) - a) // 4 * 4])
        if len(b) < 24 and "Shaders_SPIRV" in g and all(x < 1 << 16 for x in wds):
            return True   # solo operandos (ID): números de 16 bits que asigna el compilador
        for ini in range(min(len(wds), 6)):   # la primera instrucción completa puede empezar unas palabras después
            i, n, corto = ini, 0, False
            while i < len(wds):
                wc, op = wds[i] >> 16, wds[i] & 0xffff
                if wc == 0 or op not in SPIRV_DECL | SPIRV_ESTRUCTURA:
                    break
                corto |= op in SPIRV_ESTRUCTURA
                i, n = i + wc, n + 1
            if (n >= 2 or n == 1 and len(b) < 24) and i >= len(wds) and ini * 4 + a <= 24 and (len(b) < 32 or not corto):
                return True
    return False


def r8_modismo(b, p):
    if p.endswith("libbionic.so") and len(b) < 64:
        cuales = (".text", ".eh_frame", ".eh_frame_hdr", ".plt")
    elif len(b) < 32:
        cuales = (".gcc_except_table",)   # cabeceras LSDA (tablas de excepciones de C++), de cualquier ELF
    else:
        return False
    for so, secs in SOS:
        i = so.find(b)
        while i >= 0:
            if any(x[0] <= i < x[1] and x[2] in cuales for x in secs):
                return True
            i = so.find(b, i + 1)
    return False


ID = re.compile(rb"[A-Za-z_$][A-Za-z0-9_$]{2,}")


def nombres(lista):
    s = set()
    for r in lista:
        with open(r, "rb") as f:
            s.update(ID.findall(f.read()))
    return s


EXT = PROPIOS = BLOB = None


def r9_identificadores(b):
    """None si no; "ext" si todos los nombres existen fuera del juego; "interfaz" si alguno solo está en el port."""
    global EXT, PROPIOS, BLOB
    if re.search(rb"\s", b) or not ID.search(b):
        return None
    if EXT is None:
        EXT = nombres(r for r in ref if not es_git(r))
        PROPIOS = nombres(lee("nombres_propios.lst"))
        BLOB = b"\n".join(EXT | PROPIOS)
    toks = list(ID.finditer(b))
    if sum(t.end() - t.start() for t in toks) < 0.6 * sum(c != 0 for c in b):
        return None
    clase = "ext"
    for t in toks:
        x = t.group()
        entero = t.start() > 0 and t.end() < len(b)
        if x in EXT:
            continue
        if x in PROPIOS:
            clase = "interfaz"
            continue
        if not entero and x in BLOB:   # cortado por el borde: basta con que sea parte de un nombre conocido
            continue
        return None
    return clase


mb = lambda l: sum(map(os.path.getsize, l)) / 1048576
print(f"# Auditoría de {os.path.basename(rpm)} ({os.path.getsize(rpm) / 1048576:.1f} MB)\n")
print(f"- Paquete: {len(paquete)} ficheros, {mb(paquete):.1f} MB sin comprimir")
cuenta = collections.Counter("APK" if p.endswith(".apk") else "C++ generado" if "/recomp/all/" in p else "caché BC7" if "/bc7/" in p
                             else "assets descomprimidos" if "/decomp/" in p else "assets" if "/assets/" in p else os.path.basename(p) for p in juego)
print(f"- Contenido del juego (hash y trozos): {len(juego)} ficheros, {mb(juego):.0f} MB: " + ", ".join(f"{k} {v}" for k, v in cuenta.items()))
print(f"- Juego compilado (hash y símbolos): {len(compilado)} ficheros, {mb(compilado):.0f} MB (objetos del C++ generado y libpb3.so)")
print(f"- Referencias: {len(ref)} ficheros, {mb(ref):.0f} MB")
for f in ("huellas.log", "huellas2.log", "resumen1.txt"):
    print("  - " + open(f"{w}/{f}").read().strip().replace("\n", "; "))
fallos = 0

hj = {sha(p): p for p in juego + compilado}
iguales = [(rel(p), hj[h]) for p in paquete if (h := sha(p)) in hj]
print(f"\n## 1. Hash completo\n\nFicheros del paquete iguales a uno del juego: **{len(iguales)}**")
for a, b in iguales:
    print(f"- {a} = {b}")
fallos += len(iguales)

# R3/R4: lo que cubren las referencias, por fragmento (unión de intervalos).
frag = [l.split("\t") for l in lee("fragmentos.tsv")]   # desplazamiento, longitud, veces, paquete, pos. paquete, juego
ini = sorted((int(f[0]), int(f[1])) for f in frag)
starts = [o for o, _ in ini]
import bisect
cubre = collections.defaultdict(lambda: collections.defaultdict(list))   # fragmento -> referencia -> intervalos
for l in open(f"{w}/explicados.tsv"):
    rf, _, _, fp, n, _ = l.rstrip("\n").split("\t")
    fp, n = int(fp), int(n)
    j = bisect.bisect_right(starts, fp) - 1
    for i in (j, j + 1):
        if 0 <= i < len(ini):
            o, ln = ini[i]
            a, z = max(o, fp), min(o + ln, fp + n)
            if z - a >= 16:
                cubre[o][rf].append((a - o, z - o))


def cubierto(o, ln, cuales):
    iv = sorted(x for r, l in cubre.get(o, {}).items() if cuales(r) for x in l)
    hecho, fin = 0, 0
    for a, z in iv:
        if z > fin:
            hecho += z - max(a, fin)
            fin = z
    return ln - hecho <= 8, next((r for r in cubre.get(o, {}) if cuales(r)), "")


clases, ejemplos, malos, interfaz = collections.Counter(), collections.defaultdict(list), [], set()
fb = open(f"{w}/fragmentos.bin", "rb")
for o, n, veces, p, pp, g in frag:
    o, n, pp = int(o), int(n), int(pp)
    fb.seek(o)
    b = fb.read(n)
    r = ""
    if r1_relleno(b):
        c = "R1 relleno o espacios"
    elif r2_tabla(b):
        c = "R2 tabla genérica (progresión, enteros pequeños)"
    elif (x := cubierto(o, n, lambda r: not es_git(r)))[0]:
        r = x[1]
        c = ("R3 bibliotecas aarch64 del NDK" if "android-ndk" in r else "R3 fuentes de terceros o sus objetos" if "/src/" in r or "/bc7/mesa/" in r or "bc7conv.dir" in r
             else "R3 licencias e iconos del sistema" if r.startswith("/usr/share/") else "R3 bibliotecas de Fedora")
    elif es_codigo(g) and (x := cubierto(o, n, es_git))[0]:
        c, r = "R4 código del port (git), frente al código del juego", x[1]
    elif r5_numeros(b, g):
        c = "R5 números (metadatos) frente al C++ generado"
    elif r6_cabecera_elf(b, p, pp):
        c = "R6 cabeceras ELF"
    elif r7_spirv(b, g):
        c = "R7 declaraciones estándar de SPIR-V"
    elif r8_modismo(b, p):
        c = "R8 modismo AArch64 de menos de 64 bytes (código o CFI)"
    elif (k := r9_identificadores(b)) == "ext":
        c = "R9 nombres que existen fuera del juego (API, secciones ELF, firmas JNI)"
    elif k == "interfaz":
        c = "R9 nombres de la interfaz del juego que implementa el runtime"
        interfaz.update(t for t in ID.findall(b) if t in PROPIOS and t not in EXT)
    else:
        c = "SIN EXPLICAR"
        malos.append((n, rel(p), g, b))
    clases[c] += 1
    if c != "SIN EXPLICAR" and len(ejemplos[c]) < 5:
        ejemplos[c].append(f"{n} B, {rel(p)} ∩ {os.path.basename(g)}{', también en ' + os.path.basename(r) if r else ''}: {b[:56]!r}")
print(f"\n## 2. Trozos de 16 bytes o más compartidos con el contenido del juego\n")
print(f"Fragmentos distintos: {len(frag)}. Reglas: tools/auditoria/explica.py.")
for c, v in sorted(clases.items()):
    print(f"- {c}: {v}")
    for e in ejemplos[c]:
        print(f"  - {e}")
if interfaz:
    print(f"\nNombres de la interfaz del juego en el paquete ({len(interfaz)}): " + ", ".join(sorted(f"`{t.decode()}`" for t in interfaz)))
for n, p, g, b in sorted(malos, reverse=True)[:40]:
    print(f"  - **{n} B** en {p} ∩ {g}: {b[:48].hex()} {b[:48]!r}")
with open(f"{w}/sin_explicar.tsv", "w") as f:
    for n, p, g, b in sorted(malos, reverse=True):
        f.write(f"{n}\t{p}\t{g}\t{b.hex()}\n")
fallos += len(malos)
print("\nCalibración de R8 (libbionic.so frente a libc++_shared.so del NDK, que no tiene nada del juego):")
print(open(f"{w}/calibracion.txt").read().strip())

comunes = lee("simbolos_comunes.txt")
print(f"\n## 3. Símbolos\n\nSímbolos fuertes de los objetos del juego: {len(lee('simbolos_juego.txt'))}; definidos también en el paquete: **{len(comunes)}**")
for s in comunes[:20]:
    print(f"- `{s}`")
fallos += len(comunes)
print(f"\nresultado: {'CORRECTO: nada del juego en el paquete' if not fallos else f'FALLO: {fallos} coincidencias sin explicar'}")
sys.exit(1 if fallos else 0)
