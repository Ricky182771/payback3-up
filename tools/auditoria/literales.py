"""literales.py FICHERO... > literales.bin — los literales de texto de C/C++ y Python, ya decodificados (\\n, \\0, \\x..) y con los
literales seguidos de C++ unidos, como quedan en el binario. Para que la auditoría reconozca el texto que el propio port
escribe (las plantillas del recompilador, sobre todo), que en las fuentes está con escapes."""
import re
import sys

LIT = re.compile(rb'((?:"(?:[^"\\\n]|\\.)*"\s*)+)')
PARTE = re.compile(rb'"((?:[^"\\\n]|\\.)*)"')
out = sys.stdout.buffer
for f in sys.argv[1:]:
    if not f.endswith((".c", ".cpp", ".h", ".hpp", ".inc", ".py")):
        continue
    try:
        texto = open(f, "rb").read()
    except OSError:
        continue
    for m in LIT.finditer(texto):
        try:
            # unicode_escape lee los bytes como Latin-1: lo que no es escape (el UTF-8) vuelve igual al codificar en Latin-1
            s = b"".join(p.decode("unicode_escape").encode("latin-1") for p in PARTE.findall(m[1]))
        except (UnicodeDecodeError, UnicodeEncodeError):
            continue
        out.write(s + b"\x00")
