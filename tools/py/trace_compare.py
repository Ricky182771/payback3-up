#!/usr/bin/env python3
"""trace_compare.py PC_DIR TELEFONO_DIR — compara las trazas por hilo de las dos bandas (M3, tarea 5).

Cada directorio es la salida de pb3_m3 (PC, recompilado) o pb3_oracle (teléfono, .so original):
<hilo>.txt, vkCreateInstance.txt, datos_internos.txt, tiempo.txt.

Normalización (y por qué es esperada): números hexadecimales de 8+ cifras dentro de texto
formateado (los %p de los logs: direcciones de heap de cada proceso) -> 0x…. Descriptores de fichero
-> fd#n por orden de aparición en el hilo: en el PC, SDL y el driver abren otros antes.
Clasificación por hilo:
  IGUAL                  mismas líneas y mismo resumen (cuentas + hashes de las funciones resumidas)
  ESPERADO (timing)      una banda es un prefijo de la otra: el hilo iba por el mismo camino y se
                         cortó en otro punto al parar en vkCreateInstance (hilos que siguen vivos:
                         audio con el reloj de 48 kHz)
  REVISAR                cualquier otra diferencia: hay que investigarla (bug o entrada distinta)
Sale con 1 si hay algo que REVISAR.
"""
import difflib
import os
import re
import sys

HEX = re.compile(r"0x[0-9a-f]{8,}")
FD = re.compile(r"^((?:fcntl|read|write|close)\(|ALooper_addFd\([^,]*, )(\d+)")


def load(path):
    lines, summary, fds = [], {}, {}
    if not os.path.exists(path):
        return None, None
    part = "lines"
    for raw in open(path, encoding="utf-8", errors="replace"):
        line = raw.rstrip("\n")
        if line.startswith("## fin"):
            part = "fin"
            continue
        if line.startswith("## resumen"):
            part = "summary"
            continue
        if part == "lines":
            line = FD.sub(lambda m: f"{m[1]}fd#{fds.setdefault(m[2], len(fds))}", line)
            lines.append(HEX.sub("0x…", line))
        elif part == "summary" and line:
            name, rest = line.split(" ", 1)
            summary[name] = rest
    return lines, summary


def first_diff(a, b):
    for i, (x, y) in enumerate(zip(a, b)):
        if x != y:
            return i
    return min(len(a), len(b))


def main(pc, ph):
    threads = sorted({f[:-4] for d in (pc, ph) for f in os.listdir(d)
                      if f.endswith(".txt") and (f.startswith("T") or f == "SLbq.txt")})
    diffs = []
    out = ["| hilo | líneas PC | líneas teléfono | resultado | detalle |", "|---|---|---|---|---|"]
    review = 0
    for t in threads:
        la, sa = load(f"{pc}/{t}.txt")
        lb, sb = load(f"{ph}/{t}.txt")
        if la is None or lb is None:
            out.append(f"| {t} | {len(la or [])} | {len(lb or [])} | REVISAR | el hilo solo existe en una banda |")
            review += 1
            continue
        det = [k for k in set(sa) | set(sb) if not (sa.get(k, "").startswith("n=*") or sb.get(k, "").startswith("n=*"))]
        sum_diff = sorted(k for k in det if sa.get(k) != sb.get(k))
        i = first_diff(la, lb)
        if la == lb and not sum_diff:
            res, d = "IGUAL", ""
        elif i == min(len(la), len(lb)):
            res = "ESPERADO (timing)"
            longer = "teléfono" if len(lb) > len(la) else "PC"
            d = f"prefijo común de {i} líneas; el {longer} siguió {abs(len(la) - len(lb))} líneas más"
            if sum_diff:
                d += f"; resúmenes distintos por lo mismo: {', '.join(sum_diff)}"
        else:
            res, d = "REVISAR", f"primera diferencia en la línea {i + 1}: PC `{la[i][:90]}` / teléfono `{lb[i][:90]}`"
            review += 1
            diffs += [f"--- {t}"] + [x[:200] for x in difflib.unified_diff(la, lb, "PC", "teléfono", n=0, lineterm="")][2:40]
        out.append(f"| {t} | {len(la)} | {len(lb)} | {res} | {d} |")
    for f in ("vkCreateInstance.txt", "vkCreateDevice.txt", "datos_internos.txt"):
        a, b = (open(f"{d}/{f}").read() if os.path.exists(f"{d}/{f}") else None for d in (pc, ph))
        if a is None and b is None and f.startswith("vk"):
            continue   # cada parada (PB3_STOP) escribe solo el suyo
        ok = a is not None and a == b
        review += not ok
        out.append(f"| {f} | | | {'IGUAL' if ok else 'REVISAR'} | {'' if ok else 'distinto'} |")
    print("\n".join(out))
    if diffs:
        print("\n```diff\n" + "\n".join(diffs) + "\n```")
    print(f"\nresumen: {review} cosas que revisar")
    return 1 if review else 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2]))
