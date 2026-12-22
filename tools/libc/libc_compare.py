#!/usr/bin/env python3
"""libc_compare.py — compara las salidas de libc_probe (tarea 0 de M3) de dos bandas.

Uso: python3 -I tools/libc/libc_compare.py DIR_A DIR_B [nombre_A nombre_B]
Escribe un resumen en Markdown: por sección, líneas distintas y las primeras diferencias.
En cmp.txt distingue magnitud y signo (el juego solo debería depender del signo).
Devuelve 0 si todo es igual (cmp: si los signos son iguales).
"""
import os
import re
import sys


def main():
    a, b = sys.argv[1], sys.argv[2]
    na, nb = (sys.argv[3], sys.argv[4]) if len(sys.argv) > 4 else ("A", "B")
    print(f"# libc_probe: {na} frente a {nb}\n")
    print("| sección | líneas | distintas | ejemplo |")
    print("|---|---|---|---|")
    bad = 0
    for f in sorted(os.listdir(a)):
        la, lb = open(os.path.join(a, f)).read().splitlines(), open(os.path.join(b, f)).read().splitlines()
        diff = [(x, y) for x, y in zip(la, lb) if x != y] + [("(falta)", "")] * abs(len(la) - len(lb))
        if f == "cmp.txt":
            sg = lambda v: (v > 0) - (v < 0)
            ns = sum(any(sg(int(p)) != sg(int(q)) for p, q in zip(re.findall(r"=(-?\d+)", x), re.findall(r"=(-?\d+)", y)))
                     for x, y in diff)
            bad += ns != 0
            print(f"| {f} | {len(la)} | {len(diff)} de magnitud, **{ns} de signo** | {diff[0][0][:60]!r} / {diff[0][1][:60]!r} |" if diff
                  else f"| {f} | {len(la)} | 0 | |")
            continue
        bad += bool(diff)
        ex = f"`{diff[0][0][:70]}` / `{diff[0][1][:70]}`" if diff else ""
        print(f"| {f} | {len(la)} | {len(diff)} | {ex} |")
    print(f"\nresumen: {'IGUALES' if not bad else f'{bad} secciones distintas'}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
