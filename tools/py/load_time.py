#!/usr/bin/env python3
"""load_time.py LOG_DE_MEMORIA... — segundo en que termina la carga: el juego libera entonces la pantalla de
carga y la memoria de GPU baja >= 40 MB en 1 s (memwatch.py muestrea cada 0,25 s). El tiempo por frame no
sirve para esto: durante la carga va limitado a 60 fps."""
import sys


def load_end(rows, drop=40, after=30):
    for i in range(4, len(rows)):
        if rows[i][0] > after and rows[i - 4][1] - rows[i][1] >= drop:
            return rows[i][0]


assert load_end([(30 + n / 4, 2200 if n < 20 else 2140) for n in range(40)]) == 35.0
for f in sys.argv[1:]:
    rows = [(float(c[0]), int(c[7])) for c in (l.split("\t") for l in open(f) if l[:1].isdigit())]
    t = load_end(rows)
    print(f"{f.split('/')[-1]}: " + (f"{t:.1f} s" if t else "sin marca"))
