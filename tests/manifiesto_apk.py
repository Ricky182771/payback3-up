"""AndroidManifest.xml binarios fabricados para las pruebas del lanzador."""
import struct


def manifest(atributos):
    """Un AXML mínimo fabricado para probar lector, nombres de split y versión."""
    cadenas = []
    for clave, valor in atributos.items():
        cadenas.extend((clave, valor))
    offsets, datos = [], bytearray()
    for cadena in cadenas:
        texto = cadena.encode()
        offsets.append(len(datos))
        datos += bytes([len(texto), len(texto)]) + texto + b"\0"
    inicio = 28 + 4 * len(cadenas)
    tabla = struct.pack("<HHIIIIII", 1, 28, inicio + len(datos), len(cadenas), 0, 0x100, inicio, 0)
    tabla += struct.pack("<" + "I" * len(cadenas), *offsets) + datos
    count = len(atributos)
    elemento = struct.pack("<HHIII", 0x102, 16, 36 + 20 * count, 1, 0xffffffff)
    elemento += struct.pack("<IIHHHHHH", 0xffffffff, 0, 20, 20, count, 0, 0, 0)
    for i in range(count):
        elemento += struct.pack("<IIIII", 0xffffffff, i * 2, i * 2 + 1, 0x03000008, i * 2 + 1)
    payload = tabla + elemento
    return struct.pack("<HHI", 3, 8, 8 + len(payload)) + payload
