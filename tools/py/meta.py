#!/usr/bin/env python3
"""meta.py — metadatos de recompilación de una versión (M8): lo que el recompilador necesita además del .so, sin Ghidra.

targets/<versión>.meta es texto y solo lleva direcciones, tamaños, cuentas, nombres del port y el sha256 del .so: ni un byte
de código ni un texto del juego. Los nombres de las funciones se sacan del .so del usuario (nombre_funcion), así que no
hace falta guardarlos.

  meta.py exportar GEN SO SALIDA     del pipeline completo (Ghidra): GEN/{entries,switches,hooks}.tsv y GEN/target_hot.txt
  meta.py generar  META SO GEN       al revés (equipo del usuario): escribe esos cuatro ficheros en GEN, iguales byte a byte
  meta.py auditar  N SO FICHERO...   falla si algún fichero comparte N bytes seguidos o más con el .so (y dice cuáles)
  meta.py version  META              la versión (para scripts)

Formato (una sección por bloque; números en hexadecimal salvo las cuentas):
  pb3-meta 1
  version 3.0.4
  so_sha256 <hex>
  so_bytes <n>
  [funciones] N        "inicio fin"         límites de cada función (la reconciliación de Ghidra y las FDE)
  [saltos] N           "br destino,destino"  tablas de salto resueltas
  [enganches] N        "dirección nombre destino"   (nombre y destino son del port; la instrucción se lee del .so)
  [calientes] N        "dirección ejecuciones"      funciones que se compilan a -O2
  [valores] N          "nombre valor clase"         targets/<versión>.toml resuelto (target.tsv), sin las firmas ni los "export"
                                                    (el runtime ya los lleva compilados: solo es para comprobarlos)
"""
import hashlib
import os
import struct
import sys

CABECERA_HOOKS = "# dirección\tnombre\tdestino\tpalabra (de targets/*.toml por target.py; recomp --hooks)\n"
CABECERA_HOT = "# funciones calientes de targets/*.toml (recomp --hot); 2.ª columna: ejecuciones medidas\n"
BASE_GHIDRA = 0x100000   # Ghidra carga el .so ahí: FUN_0034b91c es la función 0x24b91c (los comentarios del port usan ese número)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def elf(so):
    """(bytes, secciones) de un ELF64 little-endian."""
    d = open(so, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 1:
        raise SystemExit(f"{so}: no es un ELF de 64 bits little-endian")
    shoff, = struct.unpack_from("<Q", d, 0x28)
    shentsize, shnum = struct.unpack_from("<HH", d, 0x3A)
    return d, [struct.unpack_from("<IIQQQQIIQQ", d, shoff + i * shentsize) for i in range(shnum)]


def nombres_dynsym(so):
    """Dirección -> nombre del PRIMER símbolo dinámico definido (función o sin tipo) con ese valor, en el orden de .dynsym."""
    d, secs = elf(so)
    out = {}
    for s in secs:
        if s[1] != 11:   # SHT_DYNSYM
            continue
        strtab = secs[s[6]]
        for k in range(s[5] // 24):
            name, info, other, shndx, value, size = struct.unpack_from("<IBBHQQ", d, s[4] + 24 * k)
            if shndx and value and (info & 0xF) in (0, 2, 10) and value not in out:   # NOTYPE, FUNC, IFUNC
                out[value] = d[strtab[4] + name:d.index(b"\0", strtab[4] + name)].decode()
    return out


def nombre_funcion(dyn, addr):
    """El nombre de entries.tsv: el del símbolo dinámico si lo hay; si no, el número de Ghidra. Así sale igual con y sin Ghidra."""
    return dyn.get(addr) or "FUN_%08x" % (addr + BASE_GHIDRA)


def palabra(d, secs, addr):
    """La instrucción (u32) en esa dirección virtual del .so."""
    for s in secs:
        if s[1] == 1 and s[3] <= addr < s[3] + s[5] and s[2] & 4:   # PROGBITS ejecutable
            return struct.unpack_from("<I", d, s[4] + addr - s[3])[0]
    raise SystemExit(f"0x{addr:x} no está en una sección ejecutable")


def exportar(gen, so, salida):
    """Metadatos desde los ficheros del pipeline completo."""
    ver = None
    for l in open(f"{gen}/target.tsv"):
        if l.startswith("# sha256"):
            p = l.split()
            ver, sha = p[p.index("version") + 1], p[p.index("sha256") + 1]
    if sha != sha256(so):
        raise SystemExit("el .so no es el del target.tsv")
    fun = [l.split("\t")[:2] for l in open(f"{gen}/entries.tsv")]
    sal = [l.rstrip("\n").split("\t") for l in open(f"{gen}/switches.tsv")]
    eng = [l.rstrip("\n").split("\t")[:3] for l in open(f"{gen}/hooks.tsv") if not l.startswith("#")]
    cal = [l.rstrip("\n").split("\t") for l in open(f"{gen}/target_hot.txt") if not l.startswith("#")]
    # El TOML resuelto. Sus firmas no: llevan nombres de assert del .so y solo sirven para migrar. Los "export" son nombres del
    # propio .so (se leen de su .dynsym), así que tampoco.
    val = [l.rstrip("\n").split("\t") for l in open(f"{gen}/target.tsv") if not l.startswith("#")]
    val = [v for v in val if len(v) == 3 and v[2] != "export"]
    o = [f"pb3-meta 1\nversion {ver}\nso_sha256 {sha}\nso_bytes {os.path.getsize(so)}\n"]
    for titulo, filas in (("funciones", fun), ("saltos", sal), ("enganches", eng), ("calientes", cal), ("valores", val)):
        o.append(f"[{titulo}] {len(filas)}\n" + "".join(" ".join(f) + "\n" for f in filas))
    tmp = salida + ".tmp"
    open(tmp, "w").write("".join(o))
    os.replace(tmp, salida)
    print(f"{salida}: {len(fun)} funciones, {len(sal)} tablas de salto, {len(eng)} enganches, {len(cal)} calientes, "
          f"{os.path.getsize(salida)} bytes", file=sys.stderr)


def leer(meta):
    cab, sec, cur = {}, {}, None
    for l in open(meta):
        p = l.split()
        if not p:
            continue
        if p[0].startswith("["):
            cur = sec.setdefault(p[0].strip("[]"), [])
            continue
        if cur is None:
            cab[p[0]] = p[1] if len(p) > 1 else ""
        else:
            cur.append(p)
    if cab.get("pb3-meta") != "1":
        raise SystemExit(f"{meta}: no es un fichero de metadatos pb3-meta 1")
    return cab, sec


def generar(meta, so, gen):
    """Los cuatro ficheros de entrada del recompilador, a partir de los metadatos y del .so (que tiene que ser el suyo)."""
    cab, sec = leer(meta)
    if sha256(so) != cab["so_sha256"]:
        raise SystemExit(f"{so} no es el .so de la {cab['version']} (sha256 distinto)")
    d, secs = elf(so)
    dyn = nombres_dynsym(so)
    os.makedirs(gen, exist_ok=True)
    ficheros = {
        "entries.tsv": "".join(f"{a}\t{e}\t{nombre_funcion(dyn, int(a, 16))}\n" for a, e in sec["funciones"]),
        "switches.tsv": "".join(f"{b}\t{t}\n" for b, t in sec["saltos"]),
        "hooks.tsv": CABECERA_HOOKS + "".join(f"{a}\t{n}\t{t}\t{palabra(d, secs, int(a, 16)):08x}\n" for a, n, t in sec["enganches"]),
        "target_hot.txt": CABECERA_HOT + "".join(f"{a}\t{n}\n" for a, n in sec["calientes"]),
    }
    for n, t in ficheros.items():
        with open(f"{gen}/{n}.tmp", "w") as f:
            f.write(t)
        os.replace(f"{gen}/{n}.tmp", f"{gen}/{n}")
    print(f"{gen}: {len(sec['funciones'])} funciones, {len(sec['saltos'])} tablas, {len(sec['enganches'])} enganches, "
          f"{len(sec['calientes'])} calientes", file=sys.stderr)


def auditar(n, so, ficheros):
    so_bytes = open(so, "rb").read()
    malos = 0
    for f in ficheros:
        datos = open(f, "rb").read()
        mias = {}   # las ventanas del fichero, no las del .so: el .so tiene millones y los metadatos, pocas
        for i in range(len(datos) - n + 1):
            mias.setdefault(datos[i:i + n], i)
        vistas = set()
        for i in range(len(so_bytes) - n + 1):
            w = so_bytes[i:i + n]
            if w in mias and w not in vistas:
                vistas.add(w)
        hits = sorted(mias[w] for w in vistas)
        largo = maximo_comun(datos, so_bytes, n)
        print(f"{f}: {len(datos)} bytes, {len(hits)} trozos de {n} bytes también en el .so; coincidencia más larga: {largo} bytes")
        for p in hits[:10]:
            print(f"   en {p}: {datos[p:p + n]!r}")
        malos += bool(hits)
    if malos:
        raise SystemExit(f"auditoría: {malos} fichero(s) con trozos del .so de {n} bytes o más")
    print(f"auditoría: correcta (ningún trozo de {n} bytes o más del .so)")


def maximo_comun(datos, so_bytes, desde):
    """Longitud de la coincidencia más larga (por búsqueda binaria sobre la longitud, con conjuntos de ventanas de datos)."""
    def hay(k):
        if k > len(datos):
            return False
        mias = {datos[i:i + k] for i in range(len(datos) - k + 1)}
        return any(so_bytes[i:i + k] in mias for i in range(len(so_bytes) - k + 1))
    lo, hi = 0, desde   # hay(lo) es cierto con lo = 0
    while hay(hi):
        lo, hi = hi, hi * 2
    while hi - lo > 1:
        m = (lo + hi) // 2
        lo, hi = (m, hi) if hay(m) else (lo, m)
    return lo


def main(a):
    if len(a) == 4 and a[0] == "exportar":
        exportar(*a[1:])
    elif len(a) == 4 and a[0] == "generar":
        generar(*a[1:])
    elif len(a) >= 4 and a[0] == "auditar":
        auditar(int(a[1]), a[2], a[3:])
    elif len(a) == 2 and a[0] == "version":
        print(leer(a[1])[0]["version"])
    else:
        print(__doc__, file=sys.stderr)
        sys.exit(2)


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    main(sys.argv[1:])
