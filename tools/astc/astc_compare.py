#!/usr/bin/env python3
"""astc_compare.py — apoyo de la prueba ASTC en Vulkan (tarea 9a de M2). Imagen sintética, no del juego.

  gen  SALIDA.tga            imagen RGBA 256x256 sintética (degradados, ruido, bordes duros, alfa)
  cmp  REF.ktx  GPU.rgba     compara la decodificación de astcenc (KTX RGBA8, o RGBA16F de -dh,
                             que se convierte a UNORM8) con la de la GPU

Uso: python3 -I tools/astc/astc_compare.py gen|cmp ...
"""
import math
import random
import struct
import sys

W = H = 256


def gen(path):
    rnd = random.Random(1234)
    px = bytearray()
    for y in range(H):
        for x in range(W):
            if y < 64:                      # degradados suaves
                p = (x, y * 4, 255 - x, 255)
            elif y < 128:                   # ruido (lo peor para un códec por bloques)
                p = tuple(rnd.randrange(256) for _ in range(3)) + (255,)
            elif y < 192:                   # tablero con bordes duros + alfa variable
                c = 255 if ((x // 8) + (y // 8)) % 2 else 0
                p = (c, 255 - c, (x * 7) & 255, x)
            else:                           # anillos (frecuencias variables)
                r = math.hypot(x - 128, y - 224)
                v = int(127.5 + 127.5 * math.sin(r * r / 200))
                p = (v, v // 2, 255 - v, 255 - (y - 192) * 4)
            px += bytes((p[2], p[1], p[0], p[3]))   # TGA guarda BGRA
    # Cabecera TGA: sin color map, tipo 2 (true color sin comprimir), 32 bpp, origen arriba-izq (0x28).
    hdr = struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, W, H, 32, 0x28)
    open(path, "wb").write(hdr + px)


def read_ktx_rgba8(path):
    b = open(path, "rb").read()
    assert b[:12] == b"\xabKTX 11\xbb\r\n\x1a\n", "no es KTX 1"
    (endian, gl_type, gl_type_size, gl_format, gl_ifmt, gl_bfmt, w, h, depth, arr, faces, mips, kv) = struct.unpack("<13I", b[12:64])
    assert gl_format == 0x1908 and gl_type in (0x1401, 0x140B), f"KTX no es RGBA8/RGBA16F (type {gl_type:#x}, format {gl_format:#x})"
    off = 64 + kv
    size = struct.unpack("<I", b[off:off + 4])[0]
    data = b[off + 4:off + 4 + size]
    if gl_type == 0x140B:
        # fp16 (decodificación por defecto de Vulkan) -> UNORM8 como hace la conversión de formato
        # de la GPU: redondeo al más cercano de clamp(f, 0, 1) * 255.
        data = bytes(int(min(max(f, 0.0), 1.0) * 255 + 0.5) for f in struct.unpack(f"<{len(data) // 2}e", data))
    return w, h, data


def cmp(ref_path, gpu_path):
    w, h, ref = read_ktx_rgba8(ref_path)
    gpu = open(gpu_path, "rb").read()
    assert len(ref) == len(gpu) == w * h * 4, (len(ref), len(gpu), w, h)
    diffs = [abs(a - b) for a, b in zip(ref, gpu)]
    n_diff = sum(1 for d in diffs if d)
    mse = sum(d * d for d in diffs) / len(diffs)
    psnr = "inf" if mse == 0 else f"{10 * math.log10(255 * 255 / mse):.2f} dB"
    first = next((i for i, d in enumerate(diffs) if d), None)
    where = "" if first is None else f"; primer distinto en x={first // 4 % w} y={first // 4 // w} canal {first % 4}"
    print(f"{gpu_path}: {w}x{h}, {n_diff} de {len(diffs)} canales distintos, dif. máx {max(diffs)}, PSNR {psnr}{where}")
    return n_diff


if __name__ == "__main__":
    if sys.argv[1] == "gen":
        gen(sys.argv[2])
    elif sys.argv[1] == "cmp":
        sys.exit(1 if cmp(sys.argv[2], sys.argv[3]) else 0)
    else:
        sys.exit(__doc__)
