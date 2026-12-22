#!/usr/bin/env python3
"""libm_compare.py — compara las salidas de libm_probe del teléfono (bionic) y del PC (glibc).

Por función: cuántas salidas difieren bit a bit y, para las de coma flotante, la diferencia
máxima en ULP (NaN con NaN cuenta como igual aunque cambie la carga útil).

Uso: python3 -I tools/libm/libm_compare.py DIR_TELEFONO DIR_PC
"""
import os
import struct
import sys
from array import array

KIND = {"lroundf": "q", "llrintf": "q", "frexp": "dq"}   # el resto: f si acaba en f, si no d


def kind(name):
    return KIND.get(name, "f" if name.endswith("f") else "d")


def ordered(v, bits):
    """Entero monótono con el valor (para medir ULP con signo)."""
    return v if v < (1 << (bits - 1)) else (1 << (bits - 1)) - v


def main():
    a_dir, b_dir = sys.argv[1], sys.argv[2]
    print("| función | salidas | distintas | % | máx. ULP | ejemplo (entrada no guardada: índice) |")
    print("|---|---|---|---|---|---|")
    total_bad = 0
    for fn in sorted(os.listdir(a_dir)):
        name = fn[:-4]
        A, B = open(os.path.join(a_dir, fn), "rb").read(), open(os.path.join(b_dir, fn), "rb").read()
        k = kind(name)
        if k == "dq":   # frexp: (double mantisa, int64 exponente)
            n = len(A) // 16
            pa = [struct.unpack_from("<dq", A, 16 * i) for i in range(n)]
            pb = [struct.unpack_from("<dq", B, 16 * i) for i in range(n)]
            bad = [i for i in range(n) if pa[i] != pb[i] and not (pa[i][0] != pa[i][0] and pb[i][0] != pb[i][0])]
            print(f"| `{name}` | {n} | {len(bad)} | {100 * len(bad) / n:.4f} | - | {bad[0] if bad else ''} |")
            total_bad += bool(bad)
            continue
        code, bits = {"f": ("I", 32), "d": ("Q", 64), "q": ("q", 64)}[k]
        ia, ib = array(code, A), array(code, B)
        n, bad, max_ulp, first = len(ia), 0, 0, None
        exp_mask = 0x7F800000 if bits == 32 else 0x7FF0000000000000
        frac_mask = 0x007FFFFF if bits == 32 else 0x000FFFFFFFFFFFFF
        for i in range(n):
            x, y = ia[i], ib[i]
            if x == y:
                continue
            if k != "q":
                nan_x = (x & exp_mask) == exp_mask and x & frac_mask
                nan_y = (y & exp_mask) == exp_mask and y & frac_mask
                if nan_x and nan_y:
                    continue
                max_ulp = max(max_ulp, abs(ordered(x, bits) - ordered(y, bits)))
            bad += 1
            if first is None:
                first = i
        ulp = "-" if k == "q" else (str(max_ulp) if max_ulp < 1 << 20 else "enorme")
        print(f"| `{name}` | {n} | {bad} | {100 * bad / n:.4f} | {ulp} | {'' if first is None else first} |")
        total_bad += bool(bad)
    print(f"\nfunciones con alguna diferencia: {total_bad}")


if __name__ == "__main__":
    main()
