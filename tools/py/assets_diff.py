#!/usr/bin/env python3
"""assets_diff.py ANÁLISIS_VIEJO ANÁLISIS_NUEVO — qué assets cambian entre dos versiones y si sus formatos siguen siendo los mismos.

Formato: los 4 primeros bytes; en los LZMA, los de lo que llevan dentro (DECOMP). Un formato que no estaba es trabajo a mano."""
import collections
import hashlib
import os
import sys


def scan(root):
    out, base = {}, root + "/ext/base/assets"
    for d, _, files in os.walk(base):
        for f in files:
            rel = os.path.relpath(d + "/" + f, base)
            data = open(d + "/" + f, "rb").read()
            dec = f"{root}/decomp/{rel}"
            magic = ("lzma:" + repr(open(dec, "rb").read(4)) if os.path.isfile(dec) else repr(data[:4])) if not f.endswith((".dat", ".prof", ".profm")) else "datos"
            out[rel] = (len(data), hashlib.sha256(data).hexdigest(), os.path.splitext(f)[1] + " " + magic)
    return out


a, b = scan(sys.argv[1]), scan(sys.argv[2])
for k in sorted(b.keys() - a.keys()):
    print(f"nuevo     {k}  {b[k][0]} bytes  {b[k][2]}")
for k in sorted(a.keys() - b.keys()):
    print(f"eliminado {k}  {a[k][0]} bytes")
changed = [k for k in sorted(a.keys() & b.keys()) if a[k][1] != b[k][1]]
for k in changed:
    print(f"cambia    {k}  {a[k][0]} -> {b[k][0]} bytes" + ("" if a[k][2] == b[k][2] else f"  FORMATO {a[k][2]} -> {b[k][2]}"))
kinds = collections.Counter(os.path.dirname(k) or "." for k in changed)
print("cambios por carpeta: " + ", ".join(f"{k} {v}" for k, v in kinds.items()))
tex = [k for k in b if k.endswith(".amct")]
same = {v[1] for k, v in a.items() if k.endswith(".amct")}
print(f"texturas .amct: {sum(b[k][1] in same for k in tex)} de {len(tex)} idénticas (su entrada de la caché BC7 sirve)")
new = {v[2] for v in b.values()} - {v[2] for v in a.values()}
print(f"assets: {len(b)}, iguales {sum(k in a and a[k][1] == v[1] for k, v in b.items())}, cambian {len(changed)}, nuevos {len(b.keys() - a.keys())}, "
      f"eliminados {len(a.keys() - b.keys())}; formatos nuevos: {', '.join(sorted(new)) or 'ninguno'}")
