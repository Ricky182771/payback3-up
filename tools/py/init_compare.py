#!/usr/bin/env python3
"""init_compare.py — DT_INIT_ARRAY en Unicorn y comparación con el recompilado (tarea 7 de M2).

  oracle  SO SALIDA.bin            ejecuta los constructores en el oráculo (base 0x40000000) y
                                   vuelca el segmento RW + la lista de __cxa_atexit (formato PBM1,
                                   el mismo que tests/test_init.cpp)
  compare SO ORACULO.bin RECOMP.bin  compara los dos volcados sección a sección

Cualquier diferencia es un bug, salvo las palabras que una relocación apunta a un OBJETO
importado (stdout, __stack_chk_guard...): el runtime usa objetos del host y el oráculo los suyos.
Esas se cuentan aparte.

Uso: python3 -I tools/py/init_compare.py oracle|compare ...
"""
import re
import struct
import subprocess
import sys

sys.path.insert(0, __file__.rsplit("/", 1)[0])
from oracle import BASE, Oracle, GuestError  # noqa: E402

R_ABS64, R_GLOB_DAT = 257, 1025


def sections(so):
    out = subprocess.run(["llvm-readelf", "-SW", so], capture_output=True, text=True, check=True).stdout
    secs = []
    for m in re.finditer(r"\]\s+(\S+)\s+\S+\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)", out):
        name, addr, size = m.group(1), int(m.group(2), 16), int(m.group(3), 16)
        if addr:
            secs.append((name, addr, size))
    return secs


def read_dump(path):
    b = open(path, "rb").read()
    assert b[:4] == b"PBM1", path
    start, n = struct.unpack_from("<QQ", b, 4)
    mem = b[20:20 + n]
    k, = struct.unpack_from("<I", b, 20 + n)
    ax = [struct.unpack_from("<QQQ", b, 24 + n + 24 * i) for i in range(k)]
    # M3: lista opcional de objetos de sincronización (mutex/cond/rwlock) cuyos bytes el runtime
    # guarda en formato glibc (runtime/sync.cpp): u32 m, m x (u64 dirección relativa, u32 tamaño).
    p = 24 + n + 24 * k
    mask = []
    if len(b) >= p + 4:
        m, = struct.unpack_from("<I", b, p)
        mask = [struct.unpack_from("<QI", b, p + 4 + 12 * i) for i in range(m)]
    return start, mem, ax, mask


def write_dump(path, start, mem, ax):
    with open(path, "wb") as f:
        f.write(b"PBM1" + struct.pack("<QQ", start, len(mem)) + mem + struct.pack("<I", len(ax)))
        for e in ax:
            f.write(struct.pack("<QQQ", *e))


def cmd_oracle(so, out):
    o = Oracle(so)
    secs = {n: (a, s) for n, a, s in sections(so)}
    arr, sz = secs[".init_array"]
    for i in range(sz // 8):
        fn, = struct.unpack("<Q", o.read(BASE + arr + 8 * i, 8))
        print(f"init_array[{i}] = 0x{fn - BASE:x}")
        o.call(fn - BASE)
    lo, (bss, bss_size) = secs[".data.rel.ro"][0], secs[".bss"]
    mem = o.read(BASE + lo, bss + bss_size - lo)
    write_dump(out, lo, mem, o.atexit)
    used = sorted({c[0] for c in o.calls})
    print(f"{sz // 8} constructores; {len(o.atexit)} __cxa_atexit; imports usados: {', '.join(used)}")


def cmd_compare(so, a_path, b_path):
    sa, ma, axa, ka = read_dump(a_path)
    sb, mb, axb, kb = read_dump(b_path)
    assert sa == sb and len(ma) == len(mb), "volcados de regiones distintas"
    masked = set()
    for a, n in ka + kb:
        masked.update(range(a, a + n))
    o = Oracle(so)   # solo para las relocaciones y los símbolos
    import_obj = set()
    for off, typ, sym, add in o.elf.relocs():
        if typ in (R_ABS64, R_GLOB_DAT):
            name, value, shndx, stype = o.elf.syms[sym]
            if shndx == 0 and stype == 1:
                import_obj.add(off)
    objs = sorted((v, n) for n, v, sh, t in o.elf.syms if sh and t == 1)
    def where(off):
        best = None
        for v, n in objs:
            if v <= off:
                best = (v, n)
            else:
                break
        return f"{best[1]}+0x{off - best[0]:x}" if best and off - best[0] < 1 << 20 else ""
    print("| sección | bytes | distintos | palabras de imports de datos (esperado) | palabras de mutex/cond enmascaradas |")
    print("|---|---|---|---|---|")
    bugs = []
    for name, addr, size in sections(so):
        if addr < sa or addr + size > sa + len(ma):
            continue
        nd = nexp = nmask = 0
        for w in range(addr & ~7, addr + size, 8):
            i = w - sa
            if ma[i:i + 8] == mb[i:i + 8]:
                continue
            if all(w + j in masked or ma[i + j] == mb[i + j] for j in range(8)):
                nmask += 1
                continue
            if w in import_obj:
                nexp += 1
                continue
            for j in range(8):
                if addr <= w + j < addr + size and ma[i + j] != mb[i + j]:
                    nd += 1
            bugs.append((name, w))
        print(f"| {name} | {size} | {nd} | {nexp} | {nmask} |")
    print(f"\n__cxa_atexit: oráculo {len(axa)}, recompilado {len(axb)}, {'IGUALES' if axa == axb else 'DISTINTOS'}")
    if axa != axb:
        for i, (x, y) in enumerate(zip(axa, axb)):
            if x != y:
                print(f"  primera diferencia en #{i}: oráculo {tuple(hex(v) for v in x)} recompilado {tuple(hex(v) for v in y)}")
                break
    for name, w in bugs[:40]:
        i = w - sa
        print(f"  DIFERENCIA {name} 0x{w:x} {where(w)}: oráculo {ma[i:i + 8].hex()} recompilado {mb[i:i + 8].hex()}")
    # Para saber que la comparación no es trivial: bytes que los constructores cambiaron respecto
    # a la imagen recién reubicada (el Oracle de arriba no ha ejecutado nada).
    fresh = o.read(BASE + sa, len(ma))
    changed = sum(1 for x, y in zip(fresh, ma) if x != y)
    print(f"bytes escritos por los constructores (distintos de la imagen recién reubicada): {changed}")
    print(f"\nresumen DT_INIT_ARRAY: {len(bugs)} palabras distintas (bugs) en {len(ma)} bytes comparados")
    return 1 if bugs or axa != axb else 0


if __name__ == "__main__":
    if sys.argv[1] == "oracle":
        try:
            cmd_oracle(sys.argv[2], sys.argv[3])
        except GuestError as e:
            sys.exit(f"oráculo: {e}")
    elif sys.argv[1] == "compare":
        sys.exit(cmd_compare(sys.argv[2], sys.argv[3], sys.argv[4]))
    else:
        sys.exit(__doc__)
