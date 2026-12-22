#!/usr/bin/env python3
"""Decodifica packets.bin con el Opus ORIGINAL (ARM en Unicorn) y lo compara bit a bit con
pcm_recomp.bin (salida del Opus recompilado, ver test_opus.cpp).

Uso: opus_oracle.py libpayback3.so DIR   (DIR contiene packets.bin y pcm_recomp.bin)
"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "py"))
from oracle import Oracle  # noqa: E402

# Con un closure.txt como último argumento se mide qué parte del cierre ejecuta la prueba (10x más lento).
covered = set() if len(sys.argv) > 3 else None


def coverage_report(closure_txt):
    """% de instrucciones del cierre recompilado que el ARM original ejecutó durante la prueba."""
    total = hit = 0
    for line in open(closure_txt):
        a, _name, n, _ok = line.rstrip("\n").split("\t")
        a, n = int(a, 16), int(n)
        total += n
        hit += sum(1 for k in range(n) if a + 4 * k in covered)
    print(f"cobertura de la prueba: {hit}/{total} instrucciones del cierre ejecutadas ({100 * hit / total:.1f} %)")

so, d = sys.argv[1:3]
pk = open(os.path.join(d, "packets.bin"), "rb").read()
rec = open(os.path.join(d, "pcm_recomp.bin"), "rb").read()
assert pk[:4] == b"OPKT"
nstreams, = struct.unpack_from("<I", pk, 4)
p, r = 8, 0
o = Oracle(so, coverage=covered)
get_size, init, decode = (o.export(n) for n in ("opus_decoder_get_size", "opus_decoder_init", "opus_decode"))
out = bytearray()
bad_streams = 0
t0 = time.time()
for s in range(nstreams):
    ch, frame, npk = struct.unpack_from("<III", pk, p)
    p += 12
    size = o.call(get_size, [ch]) & 0xFFFFFFFF
    st = o.alloc(size)
    assert o.call(init, [st, 48000, ch]) & 0xFFFFFFFF == 0
    data, pcm = o.alloc(1500), o.alloc(5760 * 2 * 2)
    first_diff = None
    for i in range(npk):
        ln, = struct.unpack_from("<i", pk, p)
        p += 4
        if ln >= 0:
            o.write(data, pk[p:p + ln])
            p += ln
            ret = o.call(decode, [st, data, ln, pcm, 5760, 0])
        else:
            ret = o.call(decode, [st, 0, 0, pcm, frame, 0])
        ret = struct.unpack("<i", struct.pack("<I", ret & 0xFFFFFFFF))[0]
        mine = struct.pack("<i", ret) + (o.read(pcm, ret * ch * 2) if ret > 0 else b"")
        out += mine
        theirs = rec[r:r + len(mine)]
        r += 4 + max(struct.unpack_from("<i", rec, r)[0], 0) * ch * 2
        if mine != theirs and first_diff is None:
            k = next(j for j in range(min(len(mine), len(theirs))) if mine[j] != theirs[j]) if len(mine) == len(theirs) else -1
            first_diff = (i, k)
    status = "BIT-EXACTO" if first_diff is None else f"DISTINTO desde el paquete {first_diff[0]} (byte {first_diff[1]})"
    bad_streams += first_diff is not None
    print(f"stream {s}: {ch} canal(es), trama {frame} muestras, {npk} paquetes: {status}")
open(os.path.join(d, "pcm_oracle.bin"), "wb").write(out)
same = bytes(out) == rec
print(f"\nresumen oráculo Opus: {nstreams - bad_streams}/{nstreams} streams bit-exactos; fichero completo "
      f"{'IDÉNTICO' if same else 'DISTINTO'} ({len(out)} bytes); {time.time() - t0:.1f} s en Unicorn")
for line in o.out:
    print("fprintf del invitado:", line.strip())
if len(sys.argv) > 3:
    coverage_report(sys.argv[3])
sys.exit(0 if same else 1)
