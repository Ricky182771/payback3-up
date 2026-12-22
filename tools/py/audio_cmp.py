#!/usr/bin/env python3
"""audio_cmp.py OUT — compara lo que el juego encola (audio_juego.s16) con lo que sale de SDL (audio_sdl.s16).

Quita de la salida los huecos que rellenó audio.cpp (audio_huecos.tsv, posiciones en frames de lo entregado) y
el silencio inicial; lo que queda debe ser un prefijo exacto de lo encolado (al cerrar quedan bloques en la cola).
"""
import sys

F = 4  # s16 estéreo


def comparar(juego: bytes, sdl: bytes, huecos):
    """(frames iguales, frames distintos, frames encolados que no llegaron a salir)"""
    fuera = bytearray()
    pos = 0
    for a, n in huecos:
        fuera += sdl[pos * F:a * F]
        pos = a + n
    fuera += sdl[pos * F:]
    n = min(len(juego), len(fuera)) // F
    dif = sum(juego[i * F:(i + 1) * F] != fuera[i * F:(i + 1) * F] for i in range(n)) if juego[:n * F] != fuera[:n * F] else 0
    return n - dif, dif, len(juego) // F - n


def main(d):
    juego, sdl = (open(f"{d}/{f}", "rb").read() for f in ("audio_juego.s16", "audio_sdl.s16"))
    huecos = [tuple(map(int, l.split())) for l in open(f"{d}/audio_huecos.tsv")]
    ig, dif, cola = comparar(juego, sdl, huecos)
    pico = max(map(abs, memoryview(juego[:len(juego) // 2 * 2]).cast("h")), default=0)
    print(f"encolado por el juego: {len(juego)//F} frames ({len(juego)/F/48000:.1f} s), pico {pico}")
    print(f"salida de SDL: {len(sdl)//F} frames; huecos de silencio: {len(huecos)} ({sum(n for _, n in huecos)} frames)")
    print(f"frames iguales: {ig}; distintos: {dif}; aún en la cola al cerrar: {cola}")
    return 0 if dif == 0 and ig > 48000 and cola < 48000 and pico > 0 else 1


if __name__ == "__main__":
    a = bytes(range(64))
    assert comparar(a, a[:16] + b"\0" * 8 + a[16:56], [(4, 2)]) == (14, 0, 2)
    assert comparar(a, b"\1" + a[1:], [])[1] == 1
    sys.exit(main(sys.argv[1]))
