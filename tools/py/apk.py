#!/usr/bin/env python3
"""apk.py — los APK de una versión del juego (M7).

  apk.py version APK|CARPETA            comprueba SHA256SUMS si lo hay, que es Payback 3 y que trae el .so de arm64; imprime la versión
  apk.py extrae  APK|CARPETA DESTINO    cada APK a DESTINO/<nombre>/ (el .so, siempre a DESTINO/split_config.arm64_v8a/)
"""
import glob
import hashlib
import os
import shutil
import struct
import sys
import zipfile

PACKAGE, LIB = "net.apex_designs.pb3", "lib/arm64-v8a/libpayback3.so"


def manifest(xml):
    """Atributos de texto de <manifest> en un AndroidManifest.xml binario (cadenas, recursos, elementos)."""
    tipo, cabecera, largo = struct.unpack_from("<HHI", xml)
    if tipo != 3 or cabecera != 8 or largo != len(xml):
        raise ValueError("cabecera de AndroidManifest.xml inválida")
    strings, p = [], 8
    while p < len(xml):
        kind, head, size = struct.unpack_from("<HHI", xml, p)
        if not 8 <= head <= size <= len(xml) - p:
            raise ValueError("bloque de AndroidManifest.xml inválido")
        if kind == 0x0001:
            n, _, flags, start = struct.unpack_from("<IIII", xml, p + 8)
            if head < 28 or not head + 4 * n <= start <= size:
                raise ValueError("tabla de cadenas inválida")
            for i in range(n):
                q = p + start + struct.unpack_from("<I", xml, p + head + 4 * i)[0]
                if q >= p + size:
                    raise ValueError("posición de cadena inválida")
                if flags & 0x100:   # UTF-8: dos longitudes de 1 o 2 bytes
                    q += 2 if xml[q] & 0x80 else 1
                    ln = xml[q]
                    ln, q = ((ln & 0x7F) << 8 | xml[q + 1], q + 2) if ln & 0x80 else (ln, q + 1)
                    strings.append(xml[q:q + ln].decode("utf-8", "replace"))
                else:
                    ln, = struct.unpack_from("<H", xml, q)
                    strings.append(xml[q + 2:q + 2 + 2 * ln].decode("utf-16-le", "replace"))
        elif kind == 0x0102:        # primer elemento: <manifest>
            first, step, count = struct.unpack_from("<HHH", xml, p + head + 8)
            if first < 20 or step < 20 or head + first + step * count > size:
                raise ValueError("atributos de AndroidManifest.xml inválidos")
            at = [struct.unpack_from("<III", xml, p + head + first + step * i) for i in range(count)]
            return {strings[name]: strings[raw] for _, name, raw in at if raw != 0xFFFFFFFF}
        p += size
    raise ValueError("AndroidManifest.xml sin <manifest>")


def apks(path):
    return sorted(glob.glob(path + "/*.apk")) if os.path.isdir(path) else [path]


def check(path):
    sums = os.path.join(path, "SHA256SUMS")
    if os.path.isfile(sums):
        for line in open(sums):
            want, name = line.split(maxsplit=1)
            with open(os.path.join(path, name.strip().lstrip("*")), "rb") as f:
                if hashlib.file_digest(f, "sha256").hexdigest() != want:
                    sys.exit(f"apk: {name.strip()} no coincide con SHA256SUMS")
    version, has_so = None, False
    for a in apks(path):
        with zipfile.ZipFile(a) as z:
            m = manifest(z.read("AndroidManifest.xml"))
            if m.get("package") != PACKAGE:
                sys.exit(f"apk: {a} es de {m.get('package')}, no de {PACKAGE}")
            version = m.get("versionName") or version
            has_so |= LIB in z.namelist()
    if not version or not has_so:
        sys.exit(f"apk: en {path} falta {'el APK base' if not version else LIB + ' (split_config.arm64_v8a.apk)'}")
    if not all(c.isalnum() or c in ".-_" for c in version) or version.startswith("."):
        sys.exit(f"apk: versión rara: {version!r}")   # va a nombres de carpetas
    return version


def extract(path, dest):
    for a in apks(path):
        name = os.path.basename(a)[:-4]
        out = os.path.join(dest, "base" if not os.path.isdir(path) else name)
        with zipfile.ZipFile(a) as z:
            z.extractall(out)      # zipfile quita "..", raíces y unidades de los nombres
            if LIB in z.namelist() and name != "split_config.arm64_v8a":   # un solo APK con todo dentro
                so = os.path.join(dest, "split_config.arm64_v8a", LIB)
                os.makedirs(os.path.dirname(so), exist_ok=True)
                shutil.copyfile(os.path.join(out, LIB), so)
        print(f"{name}: {sum(len(f) for _, _, f in os.walk(out))} ficheros")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "version":
        print(check(sys.argv[2]))
    elif len(sys.argv) == 4 and sys.argv[1] == "extrae":
        check(sys.argv[2])
        extract(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
