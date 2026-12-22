#!/usr/bin/env python3
"""Compara la salida del LZMA recompilado (test_lzma ... DIR_SALIDA) con el ARM original en Unicorn.

Uso: lzma_oracle.py libpayback3.so DIR_ASSETS DIR_SALIDA_RECOMP
"""
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "py"))
from oracle import Oracle  # noqa: E402
from target import default_addr  # noqa: E402

lzma_alone = default_addr("lzma_alone")   # targets/<versión>.toml

# Con un closure.txt como último argumento se mide qué parte del cierre ejecuta la prueba (10x más lento).
covered = set() if len(sys.argv) > 4 else None


def coverage_report(closure_txt):
    """% de instrucciones del cierre recompilado que el ARM original ejecutó durante la prueba."""
    total = hit = 0
    for line in open(closure_txt):
        a, _name, n, _ok = line.rstrip("\n").split("\t")
        a, n = int(a, 16), int(n)
        total += n
        hit += sum(1 for k in range(n) if a + 4 * k in covered)
    print(f"cobertura de la prueba: {hit}/{total} instrucciones del cierre ejecutadas ({100 * hit / total:.1f} %)")

so, assets, recomp = sys.argv[1:4]
ok = bad = 0
for root, _, files in sorted(os.walk(recomp)):
    for fn in sorted(files):
        rel = os.path.relpath(os.path.join(root, fn), recomp)
        src = open(os.path.join(assets, rel), "rb").read()
        n, = struct.unpack_from("<Q", src, 5)
        o = Oracle(so, coverage=covered)   # oráculo nuevo por fichero: heap limpio
        s, d = o.alloc(len(src)), o.alloc(n)
        o.write(s, src)
        res = o.call(lzma_alone, [s, len(src), d, n]) & 0xFF
        want = hashlib.sha256(o.read(d, n)).hexdigest()
        got = hashlib.sha256(open(os.path.join(recomp, rel), "rb").read()).hexdigest()
        same = res == 1 and want == got
        ok += same
        bad += not same
        print(f"{'OK ' if same else 'MAL'} {rel} props=0x{src[0]:02x} sha256={want[:16]}")
print(f"\nresumen oráculo: {ok} iguales, {bad} distintos")
if len(sys.argv) > 4:
    coverage_report(sys.argv[4])
sys.exit(1 if bad else 0)
