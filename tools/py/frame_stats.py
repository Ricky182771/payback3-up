#!/usr/bin/env python3
"""frame_stats.py frame_ms.tsv [inicio:fin ...] — media, p50, p95, p99 y máximo del tiempo por frame en
tramos (segundos desde el primer present). Por defecto: todo, los primeros 45 s (carga) y desde 85 s (menú).
frame_ms.tsv: instante en ms <tab> duración del frame en ms (lo escribe pb3_m4)."""
import sys


def stats(ms):
    ms = sorted(ms)
    q = lambda p: ms[min(len(ms) - 1, int(p * len(ms)))]
    mean = sum(ms) / len(ms)
    return f"{len(ms)} frames, media {mean:.2f} ms ({1000 / mean:.1f} fps), p50 {q(.5):.2f}, p95 {q(.95):.2f}, p99 {q(.99):.2f}, máx {ms[-1]:.2f} ms"


def main():
    assert stats([10.0] * 99 + [110.0]).startswith("100 frames, media 11.00 ms (90.9 fps), p50 10.00, p95 10.00, p99 110.00")
    rows = [tuple(map(float, l.split("\t")[:2])) for l in open(sys.argv[1]) if l[:1].isdigit()]
    for r in sys.argv[2:] or ["0:1e9", "0:45", "85:1e9"]:
        a, b = map(float, r.split(":"))
        d = [dt for t, dt in rows if a * 1000 <= t < b * 1000]
        print(f"{a:g}-{'fin' if b >= 1e9 else f'{b:g}'} s: {stats(d) if d else 'sin frames'}")


main()
