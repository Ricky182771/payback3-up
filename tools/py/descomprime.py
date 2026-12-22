"""descomprime.py ASSETS SALIDA — los assets que son LZMA alone, descomprimidos con liblzma: la referencia de los tests."""
import lzma, os, sys, collections
src, dst = sys.argv[1], sys.argv[2]
stats = collections.Counter()
for root, _, files in os.walk(src):
    for fn in files:
        p = os.path.join(root, fn); rel = os.path.relpath(p, src)
        b = open(p, 'rb').read()
        try:
            out = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE).decompress(b)
        except Exception:
            print(f"RAW  {rel:60s} {len(b):>10d} magic={b[:4].hex()} {b[:4]!r}"); stats['raw'] += 1; continue
        o = os.path.join(dst, rel); os.makedirs(os.path.dirname(o), exist_ok=True); open(o, 'wb').write(out)
        print(f"LZMA {rel:60s} {len(b):>10d} -> {len(out):>10d} magic={out[:4].hex()} {out[:8]!r}"); stats['lzma'] += 1
print(dict(stats))
