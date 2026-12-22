#!/usr/bin/env python3
"""libc_usage.py — auditoría de los imports de libc cuyo resultado puede diferir entre glibc y
bionic (tarea 0 de M3). Generaliza libm_usage.py (M2 9b).

Para cada función: sitios de llamada, si alguno está en código procedural (ROAD_/TERRAIN_/
BUILDING_ y su cierre de llamadas) y, según el tipo:
  * qsort:            el comparador de cada sitio (valor constante de x3 antes del bl);
  * familia printf:   las cadenas de formato constantes que usan %f/%e/%g/%a;
  * srand:            de dónde sale la semilla (instrucciones que fijan w0 antes del bl).
Los valores constantes de registros se obtienen con una evaluación simbólica mínima hacia
delante (adrp/add/adr/mov/orr/ldr literal) sobre las 24 instrucciones previas a la llamada.

Uso: python3 -I tools/py/libc_usage.py libpayback3.so generated/functions.json > salida.md
"""
import json
import re
import sys
from collections import defaultdict

import capstone
from capstone import arm64_const as A

sys.path.insert(0, __file__.rsplit("/", 1)[0])
from libm_usage import PROC  # noqa: E402  (misma definición de "procedural")

# Funciones vigiladas: nombre -> (categoría, registro del formato o None)
WATCH = {
    # generadores pseudoaleatorios
    "rand": ("prng", None), "rand_r": ("prng", None), "srand": ("prng", None),
    "arc4random": ("prng-no-det", None), "arc4random_buf": ("prng-no-det", None), "arc4random_uniform": ("prng-no-det", None),
    # ordenación
    "qsort": ("sort", None),
    # conversión de texto a número
    **{n: ("strto", None) for n in "strtod strtof strtold strtol strtoll strtoul strtoull atoi atoll "
                                   "wcstod wcstof wcstold wcstol wcstoll wcstoul wcstoull".split()},
    "fscanf": ("scanf", 1),
    # formateo
    "snprintf": ("printf", 2), "sprintf": ("printf", 1), "fprintf": ("printf", 1), "vasprintf": ("printf", 1),
    "vfprintf": ("printf", 1), "swprintf": ("printf", 2), "strftime": ("time", None),
    # tiempo y entorno
    "time": ("time", None), "gettimeofday": ("time", None), "clock_gettime": ("time", None), "localtime": ("time", None),
    "sysconf": ("env", None), "__system_property_get": ("env", None), "getauxval": ("env", None),
    "readdir": ("env", None), "strerror": ("text", None), "strerror_r": ("text", None),
    # comparaciones: el SIGNO es igual en las dos libc; la magnitud puede no serlo
    "strcmp": ("cmp", None), "strncmp": ("cmp", None), "memcmp": ("cmp", None), "wcscmp": ("cmp", None), "wmemcmp": ("cmp", None),
}
FLOAT_CONV = re.compile(r"%[-+ #0]*(\d+|\*)?(\.(\d+|\*))?[lLhq]*[fFeEgGaA]")


class Image:
    def __init__(self, path):
        self.data = open(path, "rb").read()
        import struct
        self.struct = struct
        e_phoff, = struct.unpack_from("<Q", self.data, 0x20)
        n, = struct.unpack_from("<H", self.data, 0x38)
        self.loads = []
        for i in range(n):
            t, fl, off, va, pa, fsz, msz, al = struct.unpack_from("<IIQQQQQQ", self.data, e_phoff + 56 * i)
            if t == 1:
                self.loads.append((va, off, fsz))

    def read(self, va, n):
        for v, off, fsz in self.loads:
            if v <= va < v + fsz:
                return self.data[off + va - v: off + va - v + n]
        return None

    def cstr(self, va, wide=False):
        b = self.read(va, 512)
        if b is None:
            return None
        if wide:
            s = []
            for i in range(0, len(b) - 3, 4):
                ch, = self.struct.unpack_from("<I", b, i)
                if ch == 0:
                    break
                s.append(chr(ch) if ch < 0x110000 else "?")
            return "".join(s)
        return b.split(b"\0", 1)[0].decode("latin-1")


def reg_consts(img, md, start, end):
    """Evalúa hacia delante [start, end) y devuelve {reg: valor} con los registros constantes
    y {reg: texto} con la última instrucción que escribió cada registro."""
    code = img.read(start, end - start) or b""
    val, last = {}, {}
    for ins in md.disasm(code, start):
        ops = ins.operands
        if not ops or ops[0].type != A.ARM64_OP_REG or ins.mnemonic.startswith(("st", "cmp", "cmn", "tst", "b", "cb", "tb")):
            continue   # stores, comparaciones y saltos no escriben su primer operando
        d = ins.reg_name(ops[0].reg).replace("w", "x", 1) if ins.reg_name(ops[0].reg).startswith("w") else ins.reg_name(ops[0].reg)
        last[d] = f"{ins.mnemonic} {ins.op_str}"
        v = None
        if ins.mnemonic in ("adrp", "adr") and ops[1].type == A.ARM64_OP_IMM:
            v = ops[1].imm
        elif ins.mnemonic == "add" and len(ops) == 3 and ops[2].type == A.ARM64_OP_IMM and ops[1].type == A.ARM64_OP_REG:
            s = ins.reg_name(ops[1].reg)
            if s in val:
                v = val[s] + ops[2].imm
        elif ins.mnemonic == "mov" and ops[1].type == A.ARM64_OP_IMM:
            v = ops[1].imm & 0xFFFFFFFFFFFFFFFF
        elif ins.mnemonic == "mov" and ops[1].type == A.ARM64_OP_REG:
            s = ins.reg_name(ops[1].reg)
            v = val.get(s.replace("w", "x", 1) if s.startswith("w") else s)
        val.pop(d, None)
        if v is not None:
            val[d] = v
    return val, last


def main():
    so, fj = sys.argv[1], sys.argv[2]
    img = Image(so)
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True
    funcs = json.load(open(fj))["functions"]
    by_entry = {f["entry"]: f for f in funcs}
    callees = defaultdict(set)
    for f in funcs:
        for c in f.get("calls") or []:
            if c.get("to") and not c.get("import"):
                callees[f["entry"]].add(c["to"])
    roots = [f["entry"] for f in funcs if PROC.match(f["name"] or "")]
    proc, work = set(roots), list(roots)
    while work:
        for t in callees[work.pop()]:
            if t not in proc:
                proc.add(t)
                work.append(t)

    sites = defaultdict(list)   # import -> [(entrada de la función, dirección de la llamada)]
    for f in funcs:
        if f.get("thunk_of"):
            continue
        for c in f.get("calls") or []:
            if c.get("import") in WATCH:
                sites[c["import"]].append((f["entry"], c["from"]))

    def fname(e):
        return by_entry[e]["name"] or e

    def window(fe, at):
        """Inicio de la ventana de evaluación: 24 instrucciones antes, sin salir del rango."""
        a = int(at, 16)
        lo = a - 24 * 4
        for r0, r1 in by_entry[fe]["ranges"]:
            if int(r0, 16) <= a < int(r1, 16):
                lo = max(lo, int(r0, 16))
        return lo, a

    print("# Auditoría de libc: imports con comportamiento que puede diferir entre glibc y bionic\n")
    print(f"Procedural = {len(roots)} funciones ROAD_/TERRAIN_/BUILDING_ y {len(proc)} en su cierre de llamadas "
          "(misma definición que en M2 9b).\n")
    print("| función | categoría | sitios | procedural (directo/cierre) | ejemplo procedural |")
    print("|---|---|---|---|---|")
    for name in sorted(WATCH, key=lambda n: (WATCH[n][0], -len(sites[n]), n)):
        s = sites[name]
        direct = [x for x in s if PROC.match(by_entry[x[0]]["name"] or "")]
        clos = [x for x in s if x[0] in proc]
        ex = ", ".join(sorted({fname(x[0]) for x in clos}))[:120]
        print(f"| `{name}` | {WATCH[name][0]} | {len(s)} | {'**sí**' if clos else 'no'} ({len(direct)}/{len(clos)}) | {ex} |")

    # ---- qsort: comparadores
    print("\n## qsort: comparador por sitio de llamada\n")
    print("| sitio | función | comparador (x3) | procedural |")
    print("|---|---|---|---|")
    comps = defaultdict(list)
    for fe, at in sorted(sites["qsort"], key=lambda x: int(x[1], 16)):
        val, last = reg_consts(img, md, *window(fe, at))
        cmpf = val.get("x3")
        cs = f"0x{cmpf:x} {fname(hex(cmpf)) if hex(cmpf) in by_entry else '?'}" if cmpf is not None else f"(no constante: {last.get('x3', '?')})"
        if cmpf is not None:
            comps[hex(cmpf)].append(at)
        print(f"| {at} | {fname(fe)} | {cs} | {'sí' if fe in proc else 'no'} |")
    print(f"\nComparadores distintos: {', '.join(sorted(comps))}")

    # ---- printf: formatos con coma flotante
    print("\n## Familia printf/scanf: formatos constantes con conversiones de coma flotante\n")
    print("| función | sitio | llamador | formato | procedural |")
    print("|---|---|---|---|---|")
    nconst = defaultdict(int)
    nfloat = defaultdict(int)
    for name, (cat, freg) in WATCH.items():
        if freg is None:
            continue
        for fe, at in sorted(sites[name], key=lambda x: int(x[1], 16)):
            val, _ = reg_consts(img, md, *window(fe, at))
            fv = val.get(f"x{freg}")
            if fv is None:
                continue
            fmt = img.cstr(fv, wide=(name == "swprintf"))
            if fmt is None:
                continue
            nconst[name] += 1
            if FLOAT_CONV.search(fmt):
                nfloat[name] += 1
                print(f"| `{name}` | {at} | {fname(fe)} | `{fmt[:70]!r}` | {'sí' if fe in proc else 'no'} |")
    print()
    for name in sorted(nconst):
        print(f"- `{name}`: {len(sites[name])} sitios, {nconst[name]} con formato constante, {nfloat[name]} con %f/%e/%g/%a")

    # ---- srand: semilla
    print("\n## srand / rand_r: origen de la semilla\n")
    for fe, at in sites["srand"]:
        val, last = reg_consts(img, md, *window(fe, at))
        print(f"- srand en {at} ({fname(fe)}): w0 <- `{last.get('x0', '?')}`" + (f" = {val['x0']:#x}" if "x0" in val else ""))
    rr = defaultdict(int)
    for fe, at in sites["rand_r"]:
        rr[fname(fe)] += 1
    top = sorted(rr.items(), key=lambda kv: -kv[1])[:15]
    print(f"\nrand_r: {len(sites['rand_r'])} sitios en {len(rr)} funciones; las que más: " +
          ", ".join(f"{n} ({k})" for n, k in top))
    rp = sorted({fname(fe) for fe, at in sites["rand_r"] if fe in proc})
    print(f"\nrand_r en código procedural ({len(rp)} funciones): {', '.join(rp)}")


if __name__ == "__main__":
    main()
