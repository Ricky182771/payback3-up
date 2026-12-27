#!/usr/bin/env python3
"""test_target.py SO GEN ASSETS TOML — el resolvedor de targets/*.toml (M7), sobre la versión objetivo.

1. Sin la caché ("addr", "valor", "id") da exactamente los valores que la caché tiene guardados.
2. Una entrada que ya no encaja no se resuelve: falla, no da otro valor.
3. No queda ninguna dirección del juego escrita en el código del port ni en los guiones.
"""
import os
import re
import struct
import sys
import tempfile
from types import SimpleNamespace

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, ROOT + "/tools/py")
import migrar  # noqa: E402
from reconcile import outlines  # noqa: E402
import target  # noqa: E402

so, gen, assets, TOML = sys.argv[1:5]
KEYS = ("addr", "valor", "id")


def resolve(doc, tmp):
    migrar.write_toml(doc, tmp + "/t.toml")
    rows, fails = target.resolve(so, tmp + "/t.toml", gen, None, other=True, assets=assets, cache=False)
    return {n: v for n, v, _, _ in rows}, fails


with tempfile.TemporaryDirectory() as tmp:
    doc = target.load_toml(TOML)
    doc["hot"]["fn"] = []
    gold = {}
    for sec in ("functions", "datos", "campos", "puntos", "enganches", "frases"):
        for name, spec in doc[sec].items():
            for k in KEYS:
                if k in spec:
                    gold[name] = spec.pop(k)
    got, fails = resolve(doc, tmp)
    bad = [f"{n}: era 0x{v:x}, sale {got.get(n)}" for n, v in gold.items() if got.get(n) != v]
    assert gold and not fails and not bad, "\n".join(fails + bad)
    print(f"sin caché: {len(gold)} de {len(gold)} valores iguales a los guardados")

    doc["datos"]["kMenu"]["refs"][1] = doc["datos"]["kRunning"]["refs"][0]          # dos referencias que no coinciden
    r = doc["enganches"]["load"]["ref"]
    doc["enganches"]["load"]["ref"] = r[:-1] + ("0" if r[-1] != "0" else "1")        # un patrón que ya no está
    doc["garantias"]["armas"]["funciones"][0] = "0x10:0000000000000000"              # una función que ha cambiado
    doc["frases"]["txDrive"]["en"] = "0" * 16
    got, fails = resolve(doc, tmp)
    broken = {"kMenu", "load", "armas", "txDrive"}
    assert {f.split(":")[0] for f in fails} == broken and not broken & got.keys(), fails
    print("entradas estropeadas: 4 de 4 sin resolver")

# 2b. migrar.movida: encuentra un bloque movido, también con los registros cambiados uno a uno; dos copias no son una respuesta.
def mov(d, m):
    return 0xAA0003E0 | m << 16 | d   # mov xD, xM


old = [mov(d, m) for d, m in ((21, 0), (1, 22), (2, 21), (3, 4), (22, 5), (6, 7), (8, 21), (9, 10), (11, 22), (12, 13)) * 2]
swap = [mov({21: 22, 22: 21}.get(w & 31, w & 31), {21: 22, 22: 21}.get(w >> 16 & 31, w >> 16 & 31)) for w in old]
mixed = [mov({21: 22}.get(w & 31, w & 31), {21: 22}.get(w >> 16 & 31, w >> 16 & 31)) for w in old]   # x21 y x22 acaban en el mismo
junk = [mov(30, 29)] * 5
old[12] = swap[12] = mixed[12] = mov(14, 15)   # distinta de la primera mitad: si no, habría dos sitios
assert migrar.movida(old, junk + old, 12) == [(17, "")]
assert migrar.movida(old, junk + swap, 12) == [(17, "x21->22 x22->21")]
assert migrar.movida(old, junk + mixed, 12) == []
assert len(migrar.movida(old, old + junk + old, 12)) == 2 and len(migrar.movida(old, swap + junk + swap, 12)) == 2
print("bloques movidos: correcto")

# Un hash enmascarado compartido debe quedar sin resolver salvo que otra firma lo distinga.
resolver = target.Resolver.__new__(target.Resolver)
sig = "0x4:1234567890abcdef"
resolver.sigs = dict.fromkeys((1, 2, 3), sig)
resolver.fs = {i: ("", None, "", [(i, i + 4)]) for i in resolver.sigs}
resolver.img = SimpleNamespace(read=lambda lo, size: (lo == 1).to_bytes(size, "little"))
assert resolver.fn(resolver.unique_sig(1)) == 1
for lookup in (lambda: resolver.fn(sig), lambda: resolver.unique_sig(2),
               lambda: resolver.fn(f"{sig}!{resolver.exact_hash(2)}")):
    try:
        lookup()
    except target.NoResuelto:
        pass
    else:
        raise AssertionError("se aceptó una firma ambigua")
print("firmas ambiguas: rechazadas")

# Salto desde una función con FDE a un hueco, con vuelta a la siguiente instrucción.
code = struct.pack("<6I", 0x14000003, 0xD65F03C0, 0xD65F03C0, 0xF9400014, 0x17FFFFFD, 0xD65F03C0)
entries = [{"addr": 0, "end": 12}, {"addr": 20, "end": 24}]
assert list(outlines(code, 0, entries, [(0, 12)])) == [(12, 20)]
assert list(outlines(code, 0, entries, [(0, 4)])) == []
print("bloques separados con ida y vuelta: correcto")

values = {v for v in gold.values() if v > 0xFFFF}
seen = 0
for d in ("runtime", "runtime/android", "tools/run", "tools/bc7", "tests", "scripts", "scripts/guiones"):
    for f in sorted(os.listdir(f"{ROOT}/{d}")):
        if not f.endswith((".cpp", ".hpp", ".inc", ".sh", ".py", ".txt")):
            continue
        text = re.sub(r"//.*|^#.*", "", open(f"{ROOT}/{d}/{f}").read(), flags=re.M)
        hit = {w for w in re.findall(r"\b(?:0x)?([0-9a-f]{5,8})\b", text) if int(w, 16) in values and f != "test_target.py"}
        hit -= {"800000"}   # 8 MB: también es una constante cualquiera
        assert not hit, f"{d}/{f}: direcciones del juego escritas a mano: {hit}"
        seen += 1
print(f"sin direcciones escritas a mano en {seen} ficheros")
