#!/usr/bin/env python3
"""libm_usage.py — qué funciones de libm importa libpayback3.so y desde dónde (tarea 9b de M2).

Un import es de libm si su índice en .gnu.version apunta a la entrada "File: libm.so" de
.gnu.version_r. Los sitios de llamada salen de functions.json (calls[].import), que ya incluye
las llamadas a través de los stubs PLT.

"Procedural": funciones cuyo nombre (de asserts/exports, ver functions.json) empieza por ROAD_,
TERRAIN_ o BUILDING_, más todo lo que alcanzan por llamadas directas (cierre transitivo). Un
resultado distinto en esas funciones cambia la geometría generada, no solo un píxel.

Uso: python3 -I tools/py/libm_usage.py libpayback3.so generated/functions.json > salida.md
"""
import json
import re
import subprocess
import sys
from collections import defaultdict

PROC = re.compile(r"(ROAD|TERRAIN|BUILDING)_")


def libm_imports(so):
    out = subprocess.run(["llvm-readelf", "-V", "--dyn-syms", "-W", so], capture_output=True, text=True, check=True).stdout
    # Índice de versión que corresponde a libm.so.
    libm_idx, cur_file = set(), None
    for line in out.split("Version needs", 1)[1].splitlines():
        m = re.search(r"File: (\S+)", line)
        if m:
            cur_file = m.group(1)
        m = re.search(r"Name: \S+ .*Version: (\d+)", line)
        if m and cur_file == "libm.so":
            libm_idx.add(int(m.group(1)))
    # .gnu.version: "NNN:   v (NOMBRE)   v (NOMBRE) ..." -> índice por número de símbolo.
    vers = {}
    sec = out.split("Version symbols", 1)[1].split("Version definition", 1)[0].split("Version needs", 1)[0]
    for line in sec.splitlines():
        m = re.match(r"\s*([0-9a-f]{3,}):\s+(.*)", line)
        if m:
            base = int(m.group(1), 16)
            for i, v in enumerate(re.findall(r"(\d+)\s+\(", m.group(2))):
                vers[base + i] = int(v)
    names = set()
    for line in out.splitlines():
        p = line.split()
        if len(p) >= 8 and p[0].endswith(":") and p[0][:-1].isdigit() and p[6] == "UND":
            if vers.get(int(p[0][:-1])) in libm_idx:
                names.add(p[7].split("@")[0])
    return names


def main():
    so, fj = sys.argv[1], sys.argv[2]
    libm = libm_imports(so)
    funcs = json.load(open(fj))["functions"]
    by_entry = {f["entry"]: f for f in funcs}
    callees = defaultdict(set)
    for f in funcs:
        for c in f.get("calls") or []:
            if c.get("to") and not c.get("import"):
                callees[f["entry"]].add(c["to"])
    # Cierre de lo procedural.
    roots = [f["entry"] for f in funcs if PROC.match(f["name"] or "")]
    proc, work = set(roots), list(roots)
    while work:
        for t in callees[work.pop()]:
            if t not in proc:
                proc.add(t)
                work.append(t)
    sites = defaultdict(list)   # import -> [(función, desde)]
    for f in funcs:
        if f.get("thunk_of"):
            continue   # el propio stub PLT
        for c in f.get("calls") or []:
            imp = c.get("import")
            if imp in libm:
                sites[imp].append((f["entry"], c["from"]))
    print(f"# Funciones de libm importadas por libpayback3.so\n")
    print(f"{len(libm)} imports de libm; {sum(len(v) for v in sites.values())} sitios de llamada; "
          f"{len(roots)} funciones ROAD_/TERRAIN_/BUILDING_ y {len(proc)} en su cierre de llamadas.\n")
    print("| función | sitios | en funciones procedurales (directo/cierre) | ejemplo procedural |")
    print("|---|---|---|---|")
    for name in sorted(libm, key=lambda n: (-len(sites[n]), n)):
        s = sites[name]
        direct = [x for x in s if PROC.match(by_entry[x[0]]["name"] or "")]
        closure = [x for x in s if x[0] in proc]
        ex = by_entry[closure[0][0]]["name"] if closure else ""
        mark = "**sí**" if closure else "no"
        print(f"| `{name}` | {len(s)} | {mark} ({len(direct)}/{len(closure)}) | {ex} |")
    never = sorted(n for n in libm if not sites[n])
    if never:
        print(f"\nImportadas sin sitio de llamada conocido (¿solo por puntero?): {', '.join(never)}")


if __name__ == "__main__":
    main()
