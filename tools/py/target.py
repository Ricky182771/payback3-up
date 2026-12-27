#!/usr/bin/env python3
"""target.py — todo lo que depende de la versión del juego, por nombre y por firma (M3 0-pre; M7).

targets/<versión>.toml dice cómo encontrar cada cosa en SU libpayback3.so; "addr" y "valor" son solo la caché.

  [functions.N]   export = "símbolo" | assert = "nombre del __assert2" | sig = "TAM:HASH" (fingerprint())
  [datos.N]       refs = ["F#N", "F#N+0x68", "F#N+0x38*"]   la N-ésima referencia adrp+add/ldr de la función F; "+K" suma y
                  "*" sigue el puntero que hay ahí. Todas las referencias tienen que dar la misma dirección.
  [campos.N]      refs = ["F@R:HASH", "F@R:HASH+4"]   el operando (desplazamiento o inmediato) de la instrucción de F cuyo
                  entorno de R instrucciones a cada lado, sin desplazamientos ni destinos, tiene ese hash. Todos iguales.
                  "F@R:HASH.rd" (o .rn, .rm): el número de ese registro, para los enganches que leen o escriben uno.
                  "F@R:HASH-N": la instrucción que va N antes de esa, si ella sola no se distingue de otra.
  [puntos.N]      ref = "F@R:HASH", tras = true   la dirección de esa instrucción (tras: la siguiente; el retorno de un bl)
  [enganches.N]   ref = "F@R:HASH", destino = "-" | "ret" | nombre de un punto   (recomp --hooks)
  [frases.N]      en = "hash del texto inglés"   número de la frase en Phrases_main.dat
  [garantias.N]   funciones = ["sig"], datos = ["F#N:BYTES:HASH"]   lo que el port copia del juego y no está en un operando: vale
                  mientras esas funciones y esos bytes no cambien
  [java.valores]  respuestas de PaybackActivity con un valor inicial que no es el neutro (java_target.py)
  [[hot.fn]]      funciones calientes, con el mejor nombre que tenga cada una
F es "export:NOMBRE", "assert:NOMBRE" o una firma "0xTAM:HASH". Si varios cuerpos tienen la misma firma
enmascarada, "!HASH" añade la firma de sus bytes completos. Los targets históricos también pueden usar "/k/n".

Uso:
  target.py check    SO TOML                 falla (exit 1) si el sha256 del .so no es el del target
  target.py resolve  SO TOML GEN OUT.tsv [--assets=DIR] [--sin-cache]
                                             resuelve todo y escribe en GEN target.tsv, target.hpp, hooks.tsv, target_hot.txt y
                                             m3/java_target.inc; exige el sha256 salvo con --otra-version (solo informa)
  target.py cabeceras TOML GEN               target.hpp, m3/java_target.inc y juego_vacio.cpp con los valores guardados en el TOML ("addr",
                                             "valor", "id"): para compilar el port sin el .so (scripts/build.sh)
  target.py sitio    SO GEN 0xADDR...        cómo se escribiría una instrucción (F@R:HASH) o un dato (F#N), para añadirlos al TOML
  target.py sig      SO GEN 0xADDR...        firma de funciones
  target.py unicidad SO GEN                  cuántas funciones del .so tienen firma única
  target.py addr     TSV NOMBRE              dirección resuelta (para scripts)
  target.py hot      SO TOML GEN CUENTAS.tsv...  reescribe [[hot.fn]] con las funciones más ejecutadas (recomp --count);
                                             --cuota=0.99 (fracción de llamadas cubierta) --max=800
  target.py elegir   SO [--historicas]       versión admitida por SHA-256, o cualquier target para migrar con --historicas

OUT.tsv: cabecera "# sha256 <hex> size <n> version <v>" y líneas "nombre<TAB>0xvalor<TAB>método".
"""
import functools
import hashlib
import json
import lzma
import os
import re
import struct
import sys
import tomllib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # python3 -I no lo pone
import a64


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def load_toml(path):
    with open(path, "rb") as f:
        return tomllib.load(f)


def die(msg):
    sys.exit(f"target.py: ERROR: {msg}")


def check(so, toml):
    t = load_toml(toml)["target"]
    got = sha256(so)
    if got != t["sha256"]:
        die(f"{so} no es la versión {t['version']} del target {toml}\n"
            f"  sha256 esperado {t['sha256']}\n  sha256 obtenido {got}\n"
            f"  (crea targets/<versión>.toml para esta versión, o resuelve con --otra-version para solo informar)")
    return t


# ---------------------------------------------------------------- firma de bytes
def fnv(words):
    h = 0xcbf29ce484222325
    for w in words:
        for b in struct.pack("<I", w):
            h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return f"{h:016x}"


def fingerprint(img, ranges):
    """FNV-1a 64 de las instrucciones de la función, enmascarando lo que cambia si el código o los
    datos se mueven: destino de saltos que salen de la función, ADRP/ADR/LDR literal, y el
    imm12 de ADD/LDR/STR cuya base es un registro cargado por ADRP. Los saltos internos se
    conservan (son relativos y no cambian si la función es la misma)."""
    lo, hi = min(r[0] for r in ranges), max(r[1] for r in ranges)
    inside = lambda a: any(r0 <= a < r1 for r0, r1 in ranges)
    out, adrp_regs = [], set()
    for r0, r1 in sorted(ranges):
        code = img.read(r0, r1 - r0)
        for k in range(0, len(code) - 3, 4):
            pc = r0 + k
            w, = struct.unpack_from("<I", code, k)
            m = w

            def rel(imm, bits, shift):
                if imm & (1 << (bits - 1)):
                    imm -= 1 << bits
                return pc + (imm << shift)
            if (w & 0x7C000000) == 0x14000000:                    # B / BL
                if not inside(rel(w & 0x3FFFFFF, 26, 2)) or (w >> 31):
                    m = w & 0xFC000000
            elif (w & 0xFF000010) == 0x54000000 or (w & 0x7E000000) == 0x34000000:   # B.cond / CBZ / CBNZ
                if not inside(rel((w >> 5) & 0x7FFFF, 19, 2)):
                    m = w & ~(0x7FFFF << 5)
            elif (w & 0x7E000000) == 0x36000000:                  # TBZ / TBNZ
                if not inside(rel((w >> 5) & 0x3FFF, 14, 2)):
                    m = w & ~(0x3FFF << 5)
            elif (w & 0x9F000000) == 0x90000000:                  # ADRP
                m = w & 0x9F00001F
                adrp_regs.add(w & 31)
            elif (w & 0x9F000000) == 0x10000000:                  # ADR
                m = w & 0x9F00001F
            elif (w & 0x3B000000) == 0x18000000:                  # LDR (literal)
                m = w & ~(0x7FFFF << 5)
            elif (w & 0x7F800000) == 0x11000000 and ((w >> 5) & 31) in adrp_regs:   # ADD imm (32/64)
                m = w & ~(0xFFF << 10)
            elif (w & 0x3B000000) == 0x39000000 and ((w >> 5) & 31) in adrp_regs:   # LDR/STR imm12
                m = w & ~(0xFFF << 10)
            out.append(m)
    return f"0x{4 * len(out):x}:{fnv(out)}"


def functions(gen):
    fs = json.load(open(f"{gen}/functions.json"))["functions"]
    out = []
    for f in fs:
        if f.get("name_source") in ("plt", "thunk"):
            continue
        out.append((int(f["entry"], 16), f["name"], f.get("export_name"), f.get("name_source"),
                    [(int(a, 16), int(b, 16)) for a, b in f["ranges"]]))
    return out


def sig_index(img, fs):
    idx = {}
    for entry, _, _, _, ranges in fs:
        try:
            idx.setdefault(fingerprint(img, ranges), []).append(entry)
        except ValueError:
            pass
    return idx


def dynsym_exports(so):
    """Símbolos dinámicos definidos (nombre -> valor), sin dependencias externas."""
    d = open(so, "rb").read()
    shoff, = struct.unpack_from("<Q", d, 0x28)
    shentsize, shnum = struct.unpack_from("<HH", d, 0x3A)
    secs = [struct.unpack_from("<IIQQQQIIQQ", d, shoff + i * shentsize) for i in range(shnum)]
    out = {}
    for s in secs:
        if s[1] != 11:   # SHT_DYNSYM
            continue
        strtab = secs[s[6]]
        for k in range(s[5] // 24):
            name, info, other, shndx, value, size = struct.unpack_from("<IBBHQQ", d, s[4] + 24 * k)
            if shndx and value:
                n = d[strtab[4] + name:d.index(b"\0", strtab[4] + name)].decode()
                out[n] = value
    return out


def ctx_hash(norm, i, r):
    """El entorno de la instrucción i: r a cada lado; fuera de la función, 0xFFFFFFFF (así el principio también distingue)."""
    return fnv(norm[k] if 0 <= k < len(norm) else 0xFFFFFFFF for k in range(i - r, i + r + 1))


REGS = {"rd": 0, "rn": 5, "rm": 16}


class NoResuelto(Exception):
    pass


class Resolver:
    def __init__(self, so, gen):
        self.so, self.gen = so, gen
        self.exports = dynsym_exports(so)
        self.img = a64.Image(so).load_relocs(gen + "/relocs.tsv", self.exports)
        self.fs = {e: (name, exp if exp in self.exports else None, src, r) for e, name, exp, src, r in functions(gen)
                   if any(lo <= e < hi for lo, hi in self.img.execs)}
        self.asserts = {}
        for e, (name, _, src, _) in self.fs.items():
            if src == "assert":
                self.asserts.setdefault(name, []).append(e)

    @functools.cached_property
    def sigs(self):
        return {e: fingerprint(self.img, f[3]) for e, f in self.fs.items()}

    @functools.cached_property
    def by_sig(self):
        idx = {}
        for e in sorted(self.sigs):
            idx.setdefault(self.sigs[e], []).append(e)
        return idx

    @functools.lru_cache(None)
    def exact_hash(self, e):
        h = hashlib.sha256()
        for lo, hi in sorted(self.fs[e][3]):
            h.update(self.img.read(lo, hi - lo))
        return h.hexdigest()[:16]

    @functools.lru_cache(None)
    def track(self, e):
        return a64.track(self.img, self.fs[e][3])

    @functools.lru_cache(None)
    def norm(self, e):
        return tuple(a64.normalize(w) for _, w, _ in self.track(e))

    @functools.lru_cache(None)
    def data_refs(self, e):
        return [(i, at) for i, (_, _, at) in enumerate(self.track(e)) if at is not None]

    @functools.cached_property
    def owner(self):
        """Instrucción -> (función, índice dentro de ella)."""
        return {pc: (e, i) for e in self.fs for i, (pc, _, _) in enumerate(self.track(e))}

    # ---- de un nombre a la versión
    def fn(self, f):
        if f.startswith("export:"):
            if f[7:] in self.exports:
                return self.exports[f[7:]]
        elif f.startswith("assert:"):
            if len(self.asserts.get(f[7:], [])) == 1:
                return self.asserts[f[7:]][0]
        else:
            mask, exact, raw = f.partition("!")
            if exact:
                c = [e for e in self.by_sig.get(mask, []) if self.exact_hash(e) == raw]
                if len(c) == 1:
                    return c[0]
                raise NoResuelto(f"la firma {f} sale {len(c)} veces")
            sig, _, kn = f.partition("/")
            c = self.by_sig.get(sig, [])
            if not kn and len(c) != 1:
                raise NoResuelto(f"la firma {f} sale {len(c)} veces")
            k, n = map(int, kn.split("/")) if kn else (0, 1)
            if len(c) == n and 0 <= k < n:
                return c[k]
        raise NoResuelto(f"no está la función {f}")

    def site(self, ref):
        f, _, h = ref.rpartition("@")
        e = self.fn(f)
        r, h = h.split(":")
        h, _, back = h.partition("-")
        n = self.norm(e)
        c = [i for i in range(len(n)) if ctx_hash(n, i, int(r)) == h]
        if len(c) != 1:
            raise NoResuelto(f"el patrón {ref} sale {len(c)} veces")
        return self.track(e)[c[0] - int(back or 0)]

    def data(self, ref):
        f, n, path = re.fullmatch(r"(.+)#(\d+)((?:\+0x[0-9a-f]+|\*)*)", ref).groups()
        refs = self.data_refs(self.fn(f))
        if int(n) >= len(refs):
            raise NoResuelto(f"{ref}: la función solo tiene {len(refs)} referencias")
        return self.follow(refs[int(n)][1], path)

    def follow(self, at, path):
        for op in re.findall(r"\+0x[0-9a-f]+|\*", path):
            if op == "*":
                if at not in self.img.ptrs:
                    raise NoResuelto(f"0x{at:x} no contiene un puntero")
                at = self.img.ptrs[at]
            else:
                at += int(op[1:], 16)
        return at

    def field(self, ref):
        ref, _, k = ref.partition("+")
        ref, _, reg = ref.partition(".")
        w = self.site(ref)[1]
        v = w >> REGS[reg] & 31 if reg else a64.operand(w)
        if v is None:
            raise NoResuelto(f"{ref}: la instrucción no tiene operando")
        return v + int(k or "0", 0)

    # ---- de la versión a un nombre
    def unique_sig(self, e):
        sig = self.sigs[e]
        c = self.by_sig[sig]
        if len(c) == 1:
            return sig
        exact = self.exact_hash(e)
        if sum(self.exact_hash(other) == exact for other in c) == 1:
            return f"{sig}!{exact}"
        raise NoResuelto(f"0x{e:x}: firma ambigua incluso con los bytes completos")

    def name(self, e):
        name, exp, src, _ = self.fs[e]
        if exp:
            return "export:" + exp
        if src == "assert" and len(self.asserts[name]) == 1:
            return "assert:" + name
        return self.unique_sig(e)

    def site_name(self, pc):
        if pc not in self.owner:
            raise NoResuelto(f"0x{pc:x} no está en ninguna función")
        e, i = self.owner[pc]
        n = self.norm(e)
        for r in (4, 6, 8, 12, 16, 24, 32):
            h = ctx_hash(n, i, r)
            if sum(ctx_hash(n, k, r) == h for k in range(len(n)) if n[k] == n[i]) == 1:
                return f"{self.name(e)}@{r}:{h}"
        raise NoResuelto(f"0x{pc:x}: sin patrón único en la función 0x{e:x}")

    @functools.cached_property
    def xrefs(self):
        idx = {}
        for e in self.fs:
            for n, (_, at) in enumerate(self.data_refs(e)):
                idx.setdefault(at, []).append((e, n))
        return idx

    def data_names(self, addr, most=3):
        """Hasta tres referencias, de funciones distintas si las hay: primero las que tienen nombre y las de firma única."""
        def rank(x):
            e, n = x
            return (len(self.by_sig[self.sigs[e]]) > 1, len(self.track(e)) < 12, len(self.track(e)), n)
        candidates = sorted(self.xrefs.get(addr, []), key=rank)
        out, used = {}, set()
        for again in (False, True):
            for e, n in candidates:
                if (e, n) in out or not again and e in used:
                    continue
                try:
                    out[e, n] = f"{self.name(e)}#{n}"
                except NoResuelto:
                    continue
                used.add(e)
                if len(out) == most:
                    return list(out.values())
        return list(out.values())


def phrases(assets):
    """Las frases en inglés: [texto o None]. main: 8 idiomas x N desplazamientos (inglés, el 1.º tras el alemán); data: los textos."""
    def load(f):
        return lzma.LZMADecompressor(format=lzma.FORMAT_ALONE).decompress(open(f"{assets}/Data/Additional/{f}", "rb").read())
    main, data = load("Phrases_main.dat"), load("Phrases_data.dat")
    n = len(main) // 32
    off = struct.unpack_from(f"<{n}i", main, 4 * n)
    return [None if o < 0 else data[o:data.index(b"\0", o)] for o in off]


def phrase_hash(t):
    return hashlib.sha256(t).hexdigest()[:16]


def resolve(so, toml, gen, out_tsv, other=False, assets=None, cache=True):
    doc = load_toml(toml)
    t = doc["target"] if other else check(so, toml)
    R = Resolver(so, gen)
    rows, fails, stale = [], [], []

    def take(kind, name, spec, get):
        """Una entrada del TOML: todas sus referencias tienen que dar lo mismo."""
        try:
            got = {get(r) for r in spec.get("refs", [spec.get("ref")])}
        except NoResuelto as e:
            return fails.append(f"{name}: {e}")
        if len(got) != 1:
            return fails.append(f"{name}: las referencias no coinciden: {', '.join(hex(g) for g in sorted(got))}")
        put(kind, name, spec, got.pop())

    def put(kind, name, spec, got):
        old = spec.get("addr", spec.get("valor"))
        if cache and not other and old is not None and old != got:
            stale.append(f"{name}: caché 0x{old:x}, resuelto 0x{got:x} ({kind})")
        rows.append((name, got, kind, spec.get("nota", "")))

    def fn_id(spec):
        return "export:" + spec["export"] if "export" in spec else "assert:" + spec["assert"] if "assert" in spec else spec["sig"]

    for name, spec in doc.get("functions", {}).items():
        try:
            put(next(k for k in ("export", "assert", "sig") if k in spec), name, spec, R.fn(fn_id(spec)))
        except NoResuelto as e:
            fails.append(f"{name}: {e}")
    for name, spec in doc.get("datos", {}).items():
        take("dato", name, spec, R.data)
    for name, spec in doc.get("campos", {}).items():
        take("campo", name, spec, R.field)
    for name, spec in doc.get("puntos", {}).items():
        take("punto", name, spec, lambda r: R.site(r)[0] + (4 if spec.get("tras") else 0))
    hooks = []
    for name, spec in doc.get("enganches", {}).items():
        take("enganche", name, spec, lambda r: R.site(r)[0])
    values = {n: v for n, v, _, _ in rows}
    for name, spec in doc.get("enganches", {}).items():
        if name in values:
            d = spec["destino"]
            hooks.append((values[name], name, d if d in ("-", "ret") else f"0x{values.get(d, 0):x}", R.track(R.owner[values[name]][0])[R.owner[values[name]][1]][1]))
    if doc.get("frases"):
        if not assets:
            fails.append("frases: falta --assets")
        else:
            first, idx = values.get("kPhraseFirst", 0), {}
            for i, p in enumerate(phrases(assets)):
                if p is not None:
                    idx.setdefault(phrase_hash(p), []).append(first + i)
            for name, spec in doc["frases"].items():
                c = idx.get(spec["en"], [])
                k = spec.get("k")
                if len(c) == 1 and k is None:
                    put("frase", name, spec, c[0])
                elif k is not None and 0 <= k < len(c):
                    put("frase", name, spec, c[k])
                else:
                    fails.append(f"{name}: el hash de frase sale {len(c)} veces")
    for name, spec in doc.get("garantias", {}).items():
        bad = []
        for f in spec.get("funciones", []):
            try:
                R.fn(f)
            except NoResuelto as e:
                bad.append(str(e))
        for d in spec.get("datos", []):
            ref, n, h = d.rsplit(":", 2)
            try:
                if hashlib.sha256(R.img.read(R.data(ref), int(n))).hexdigest()[:16] != h:
                    bad.append(d)
            except NoResuelto as e:
                bad.append(str(e))
        if bad:
            fails.append(f"{name}: ha cambiado lo que lo garantiza: {', '.join(bad)}")
    # Funciones calientes: mismo orden de métodos. Una sin nombre posible solo vale por su dirección y en su versión.
    hot, hot_fails = [], 0
    for spec in doc.get("hot", {}).get("fn", []):
        try:
            hot.append((R.fn(fn_id(spec)) if {"export", "assert", "sig"} & spec.keys() else spec["addr"] if not other else R.fn("?"), spec.get("count", 0)))
        except NoResuelto:
            hot_fails += 1
    kinds = {}
    for r in rows:
        kinds[r[2]] = kinds.get(r[2], 0) + 1
    print(f"target {t['version']}: {len(rows)}/{len(rows) + len(fails)} resueltos ({', '.join(f'{k} {v}' for k, v in kinds.items())}); "
          f"calientes {len(hot)}/{len(hot) + hot_fails}")
    for s in fails:
        print("  SIN RESOLVER", s)
    for s in stale:
        print("  CACHÉ DISTINTA", s)
    if not other and (fails or stale):
        die("el target no se resuelve limpio sobre su propia versión")
    if out_tsv:
        sha, version = sha256(so), "?" if other else t["version"]
        with open(out_tsv, "w") as f:
            f.write(f"# sha256 {sha} size {len(R.img.data)} version {version}\n")
            f.writelines(f"{n}\t0x{v:x}\t{k}\n" for n, v, k, _ in rows)
        base = os.path.dirname(os.path.abspath(out_tsv))
        with open(out_tsv.rsplit(".", 1)[0] + "_hot.txt", "w") as f:
            f.write("# funciones calientes de targets/*.toml (recomp --hot); 2.ª columna: ejecuciones medidas\n")
            f.writelines(f"0x{a:x}\t{n}\n" for a, n in hot)
        if not other:
            with open(base + "/hooks.tsv", "w") as f:
                f.write("# dirección\tnombre\tdestino\tpalabra (de targets/*.toml por target.py; recomp --hooks)\n")
                f.writelines(f"0x{a:x}\t{n}\t{d}\t{w:08x}\n" for a, n, d, w in hooks)
            write_headers(base, sha, version, rows, doc)
    return rows, fails


def write_headers(base, sha, version, rows, doc):
    os.makedirs(base + "/m3", exist_ok=True)
    write_if_changed(base + "/target.hpp", header(sha, version, rows))
    write_if_changed(base + "/m3/java_target.inc", "// Generado por tools/py/target.py: valores iniciales de PaybackActivity que no son el neutro. NO va a git.\n" + "".join(
        f'{{"{k}", \'{k[k.index(")") + 1]}\', {v}, ""}},\n' for k, v in doc.get("java", {}).get("valores", {}).items()))


def cached_headers(toml, gen):
    """Lo mismo sin el .so, con los valores guardados en el TOML. juego_vacio.cpp ocupa el sitio del juego recompilado (sus tablas, vacías,
    y los enganches) para enlazar pb3_m4 y pb3_cache; en el equipo del usuario lo sustituye su libpb3.so."""
    doc = load_toml(toml)
    rows = [(n, next(s[k] for k in ("addr", "valor", "id") if k in s), kind, s.get("nota", ""))
            for sec, kind in (("functions", "sig"), ("datos", "dato"), ("campos", "campo"), ("puntos", "punto"), ("enganches", "enganche"), ("frases", "frase"))
            for n, s in doc[sec].items()]
    write_headers(gen, doc["target"]["sha256"], doc["target"]["version"], rows, doc)
    write_if_changed(gen + "/juego_vacio.cpp", """// Generado por tools/py/target.py. NO va a git.
#include "rt_host.hpp"
namespace rt {
extern const FnEntry g_fn_table[] = {{0, nullptr, nullptr}};
extern const size_t g_fn_count = 0;
extern const char* const g_import_names[] = {""};
extern const size_t g_import_count = 0;
}
""" + "".join(f"bool (*hook_{n})(rt::Ctx*) = nullptr;\n" for n in doc["enganches"]))


def write_if_changed(path, text):   # no rehacer lo que depende de la cabecera si no cambia nada
    if not os.path.exists(path) or open(path).read() != text:
        open(path, "w").write(text)


def header(sha, version, rows):
    out = ["// Generado por tools/py/target.py desde targets/*.toml. NO va a git.", "#pragma once", "#include <cstdint>", "namespace g {",
           f'constexpr char kSha256[] = "{sha}", kVersion[] = "{version}";', "constexpr uint64_t"]
    data = [r for r in rows if r[0].isidentifier() and r[2] != "enganche"]
    out += [f"    {n} = 0x{v:x}{',' if i + 1 < len(data) else ';'}" + (f"   // {note}" if note else "") for i, (n, v, _, note) in enumerate(data)]
    out += ["constexpr struct { const char* name; uint64_t at; } kNames[] = {   // para los guiones (input.cpp)"]
    out += [f'    {{"{n}", {n}}},' for n, _, k, _ in data if k == "dato"]
    return "\n".join(out + ["};", "}  // namespace g", ""])


HOT_BEGIN = "# >>> hot: generado por tools/py/target.py hot (no editar a mano)"
HOT_END = "# <<< hot"


def fn_spec(R, e):
    ref = R.name(e)
    k, _, v = ref.partition(":")
    return {k: v} if k in ("export", "assert") else {"sig": ref}


def hot_update(so, toml, gen, counts_files, share=0.99, max_n=800):
    """Las funciones más ejecutadas (suma de varios counts.tsv) hasta cubrir `share` de las
    ejecuciones, como máximo max_n, cada una con el nombre más estable que tenga."""
    check(so, toml)
    total = {}
    for cf in counts_files:
        for line in open(cf):
            a, n = line.split()
            total[int(a, 16)] = total.get(int(a, 16), 0) + int(n)
    R = Resolver(so, gen)
    order = sorted(total.items(), key=lambda kv: -kv[1])
    allc, acc, chosen = sum(total.values()), 0, []
    for a, n in order:
        if acc >= share * allc or len(chosen) >= max_n:
            break
        chosen.append((a, n))
        acc += n
    lines = [HOT_BEGIN,
             f"# {len(chosen)} funciones = {100 * acc / allc:.2f} % de {allc} ejecuciones de funciones medidas en",
             "# " + ", ".join(os.path.basename(os.path.dirname(c)) + "/" + os.path.basename(c) for c in counts_files)]
    kinds = {}
    for a, n in chosen:
        lines.append("[[hot.fn]]")
        try:
            spec = fn_spec(R, a) if a in R.fs else {}
        except NoResuelto:
            spec = {}   # las entradas secundarias y las firmas ambiguas solo sirven en esta versión
        k, v = next(iter(spec.items()), ("solo-addr", None))
        if v:
            lines.append(f'{k} = "{v}"')
        kinds[k] = kinds.get(k, 0) + 1
        lines += [f"addr = 0x{a:x}", f"count = {n}"]
    lines.append(HOT_END)
    text = open(toml).read()
    if HOT_BEGIN in text:
        text = text[:text.index(HOT_BEGIN)] + text[text.index(HOT_END) + len(HOT_END) + 1:]
    open(toml, "w").write(text.rstrip("\n") + "\n\n" + "\n".join(lines) + "\n")
    print(f"hot: {len(chosen)} funciones ({100 * acc / allc:.2f} % de las ejecuciones); por nombre: {kinds}")


def addr(tsv, name):
    for line in open(tsv):
        if not line.startswith("#"):
            n, a, _ = line.rstrip("\n").split("\t")
            if n == name:
                return int(a, 16)
    die(f"{name} no está en {tsv} (¿falta en el target?)")


def default_addr(name):
    """Dirección resuelta para los oráculos: $GEN/target.tsv (scripts/env.sh)."""
    import os
    tsv = os.environ["GEN"] + "/target.tsv"
    if not os.path.exists(tsv):
        die(f"no existe {tsv}: ejecuta tools/py/target.py resolve")
    return addr(tsv, name)


def main(a):
    if len(a) >= 3 and a[0] == "check":
        check(a[1], a[2])
        print("target ok")
    elif len(a) >= 5 and a[0] == "resolve":
        opts = {k: v for k, _, v in (x[2:].partition("=") for x in a if x.startswith("--"))}
        resolve(a[1], a[2], a[3], a[4], other="otra-version" in opts, assets=opts.get("assets"), cache="sin-cache" not in opts)
    elif len(a) == 3 and a[0] == "cabeceras":
        cached_headers(a[1], a[2])
    elif len(a) >= 4 and a[0] == "sitio":
        R = Resolver(a[1], a[2])
        for x in a[3:]:
            x = int(x, 16)
            print(f"0x{x:x}", R.site_name(x) if x in R.owner else R.data_names(x))
    elif a[0:1] == ["elegir"] and (len(a) == 2 or len(a) == 3 and a[2] == "--historicas"):
        root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "targets")
        have = {load_toml(os.path.join(root, f))["target"]["sha256"]: f[:-5] for f in sorted(os.listdir(root))
                if f.endswith(".toml") and not f.endswith(".manual.toml")
                and (len(a) == 3 or os.path.isfile(os.path.join(root, f[:-5] + ".meta")))}
        got = sha256(a[1])
        if got not in have:
            die(f"{a[1]} no es de ninguna versión con target (sha256 {got}).\n  Versiones admitidas: {', '.join(have.values())}. "
                "Para añadir esta: docs/MIGRACION.md")
        print(have[got])
    elif len(a) >= 4 and a[0] == "sig":
        img = a64.Image(a[1])
        fs = {e: r for e, _, _, _, r in functions(a[2])}
        for x in a[3:]:
            print(x, fingerprint(img, fs[int(x, 16)]))
    elif len(a) == 3 and a[0] == "unicidad":
        img, fs = a64.Image(a[1]), functions(a[2])
        idx = sig_index(img, fs)
        uniq = sum(1 for v in idx.values() if len(v) == 1)
        print(f"{len(fs)} funciones, {uniq} con firma única ({100 * uniq / len(fs):.1f} %), "
              f"{sum(len(v) for v in idx.values() if len(v) > 1)} en firmas compartidas")
    elif len(a) >= 5 and a[0] == "hot":
        opts = {k: v for k, _, v in (x[2:].partition("=") for x in a if x.startswith("--"))}
        hot_update(a[1], a[2], a[3], [x for x in a[4:] if not x.startswith("--")],
                   float(opts.get("cuota", 0.99)), int(opts.get("max", 800)))
    elif len(a) == 3 and a[0] == "addr":
        print(f"0x{addr(a[1], a[2]):x}")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
