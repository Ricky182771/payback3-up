#!/usr/bin/env python3
"""Convierte entries.json y functions.json a TSV sencillos para el recompilador en C++
(así el C++ no necesita una biblioteca JSON).

  generated/entries.tsv   addr  end  name
  generated/switches.tsv  br_addr  target1,target2,...

export_tsv.py GEN [SO]: con el .so, el nombre de cada función es el que se puede sacar de él sin Ghidra (meta.nombre_funcion,
M8), para que los metadatos del paquete den exactamente el mismo C++. Sin él, el que puso Ghidra (libbionic, litmus).
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # python3 -I no lo pone
import meta

gen = sys.argv[1] if len(sys.argv) > 1 else "generated"
dyn = meta.nombres_dynsym(sys.argv[2]) if len(sys.argv) > 2 else None
E = json.load(open(f"{gen}/entries.json"))
entries = E["entries"]
with open(f"{gen}/entries.tsv", "w") as f:
    for e in entries:
        name = meta.nombre_funcion(dyn, int(e['addr'], 16)) if dyn is not None else e['name'] or '-'
        f.write(f"{e['addr']}\t{e['end']}\t{name}\n")

funcs = json.load(open(f"{gen}/functions.json"))["functions"]
n = 0
with open(f"{gen}/switches.tsv", "w") as f:
    for fn in funcs + [E]:   # E["switches"]: las tablas que Ghidra no resolvió (reconcile.py)
        for s in fn.get("switches") or []:
            f.write(f"{s['br']}\t{','.join(s['targets'])}\n")
            n += 1
print(f"entries.tsv: {len(entries)}  switches.tsv: {n}", file=sys.stderr)
