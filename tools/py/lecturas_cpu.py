#!/usr/bin/env python3
"""lecturas_cpu.py OUT/lecturas_cpu.tsv — qué funciones leen memoria Vulkan mapeada (PB3_VK_MEMWATCH, vk_mem.inc).

Resuelve la pila del anfitrión con nm y resume por (función del juego, shim, tipo de memoria, buffer).
"""
import bisect, collections, subprocess, sys


def simbolos(ruta, cache={}):
    if ruta not in cache:
        v = []
        for op in (["-C"], ["-C", "-D"]):
            for l in subprocess.run(["nm", *op, "--defined-only", ruta], capture_output=True, text=True).stdout.splitlines():
                p = l.split(" ", 2)
                if len(p) == 3 and p[1] in "tTwWi":
                    v.append((int(p[0], 16), p[2]))
        v.sort()
        cache[ruta] = ([a for a, _ in v], [n for _, n in v])
    return cache[ruta]


def main(f):
    mapas, n = [], collections.Counter()
    for l in open(f):
        if l.startswith("# R|W"):
            continue
        if l.startswith("#"):
            p = l[2:].split()
            if len(p) >= 6:
                a, b = (int(x, 16) for x in p[0].split("-"))
                mapas.append((a, b, int(p[2], 16), p[5]))
            continue
        rw, tipo, uso, tam, pila = l.rstrip("\n").split("\t")
        marcos = []
        for pc in (int(x, 16) for x in pila.split()):
            m = next((m for m in mapas if m[0] <= pc < m[1]), None)
            if not m:
                continue
            va = pc - m[0] + m[2] + delta(m[3], m[2])
            dirs, noms = simbolos(m[3])
            i = bisect.bisect_right(dirs, va) - 1
            marcos.append(noms[i].split("(")[0] if i >= 0 else m[3].split("/")[-1])
        juego = next((x for x in marcos if x.startswith("g_")), "?")
        n[(rw, tipo, uso.replace("VK_BUFFER_USAGE_", "").replace("_BIT", ""), tam, marcos[0] if marcos else "?", juego)] += 1
    print("| accesos | L/E | tipo | buffer (usos) | bytes | instrucción en | función del juego |\n|---|---|---|---|---|---|---|")
    for k, c in sorted(n.items(), key=lambda x: (x[0][0] != "R", -x[1])):
        print("|", c, "|", " | ".join(k), "|")


def delta(ruta, off, cache={}):
    """vaddr - offset del segmento EJECUTABLE que contiene off (lld desplaza cada segmento una página)."""
    if ruta not in cache:
        cache[ruta] = []
        for l in subprocess.run(["readelf", "-lW", ruta], capture_output=True, text=True).stdout.splitlines():
            p = l.split()
            if p and p[0] == "LOAD" and "E" in p[6:-1]:
                cache[ruta].append((int(p[1], 16), int(p[2], 16), int(p[4], 16)))
    return next((v - o for o, v, s in cache[ruta] if o // 4096 * 4096 <= off < o + s), 0)


if __name__ == "__main__":
    main(sys.argv[1])
