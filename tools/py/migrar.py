#!/usr/bin/env python3
"""migrar.py — targets/<nueva>.toml a partir de targets/<vieja>.toml y los dos .so (M7). Lo llama scripts/migrar.sh.

  migrar.py VIEJA.toml SO_VIEJO GEN_VIEJO ASSETS_VIEJOS  NUEVA.toml SO_NUEVO GEN_NUEVO ASSETS_NUEVOS --version=V
            [--java-vieja=PaybackActivity.java --java-nueva=...] [--manual=NUEVA.manual.toml]

Empareja las funciones (emparejar.py) y lleva cada entrada a la versión nueva:
  datos      lo que dicen TODAS las instrucciones emparejadas que tocaban esa dirección (tienen que coincidir);
  campos     el operando de la instrucción emparejada: si la estructura creció, sale el valor nuevo;
  puntos y enganches   la instrucción emparejada, si lo que la rodea también lo está; si la función no tiene pareja (partida o unida a
             otra), en el tramo entre las dos funciones iguales más cercanas; si el bloque se movió, por un patrón exacto y único;
  frases     por el texto inglés;   garantías   la función o los bytes no han cambiado;   java   java_target.py.
Lo que no llega al umbral va a GEN_NUEVO/revision.tsv, no se escribe el TOML y se sale con 3. Se resuelve a mano en
NUEVA.manual.toml ([enganches.load] addr = 0x..., motivo = "..."; [revision] minutos = N) y se vuelve a ejecutar: docs/MIGRACION.md.
"""
import functools
import hashlib
import os
import sys
import time
from collections import Counter, defaultdict
from difflib import SequenceMatcher

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import a64
import emparejar
import java_target
import target
from target import NoResuelto

CONTEXTO = 0.75   # parte de las 8 instrucciones de cada lado que tiene que estar emparejada igual
SEGUIDAS = 8      # instrucciones iguales seguidas que identifican un bloque movido, si solo aparecen en un sitio


# ---------------------------------------------------------------- escribir el TOML
def toml_value(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return hex(v) if v > 9 else str(v)
    if isinstance(v, list):
        return "[" + ", ".join(toml_value(x) for x in v) + "]"
    return '"' + str(v).replace("\\", "\\\\").replace('"', '\\"') + '"'


HEAD = """# Target de la recompilación: Payback 3 versión {version}, libpayback3.so de split_config.arm64_v8a.
# Todo lo del .so que usan el port, los tests y los oráculos sale de aquí, por nombre y por firma; "addr" y "valor" son solo la
# caché de ESTA versión. Solo metadatos: ni código ni textos del juego. Formato: tools/py/target.py. Otra versión: docs/MIGRACION.md.
"""


def write_toml(doc, path):
    out = [HEAD.format(**doc["target"])]
    for sec, body in doc.items():
        if sec == "hot":
            continue
        if sec in ("target", "stops", "java"):
            out.append(f"[{'java.valores' if sec == 'java' else sec}]")
            body = body["valores"] if sec == "java" else body
            out += [(f"{k} = " if k.isidentifier() else f'"{k}" = ') + (str(v) if sec != "target" and isinstance(v, (int, float)) else toml_value(v) if k != "size" else str(v))
                    for k, v in body.items()] + [""]
            continue
        for name, spec in body.items():
            out.append(f"[{sec}.{name}]")
            out += [f"{k} = {toml_value(v)}" for k, v in spec.items()] + [""]
    out.append(target.HOT_BEGIN)
    for h in doc["hot"]["fn"]:
        out.append("[[hot.fn]]")
        out += [f"{k} = {hex(v) if k == 'addr' else toml_value(v) if isinstance(v, str) else v}" for k, v in h.items()]
    out.append(target.HOT_END)
    with open(path, "w") as f:
        f.write("\n".join(out) + "\n")


# ---------------------------------------------------------------- llevar una entrada
class Pendiente(Exception):
    def __init__(self, why, candidates=""):
        super().__init__(why)
        self.candidates = candidates


def movida(x, y, i, vale=lambda j: True, back=0):
    """Los sitios de y donde se repite lo que rodea a x[i]: [(j, registros que cambian de nombre)]. SEGUIDAS o más instrucciones iguales y
    seguidas que la incluyen (y las back de antes); si no hay ninguno, el doble de largas y con los registros cambiados uno a uno."""
    for most, same in ((SEGUIDAS, lambda a, b, names: a == b), (2 * SEGUIDAS, a64.renamed)):
        out = []
        for j in range(len(y)):
            names = {}
            if vale(j) and same(x[i], y[j], names):
                lo = hi = 0
                while min(i, j) > lo and same(x[i - lo - 1], y[j - lo - 1], names):
                    lo += 1
                while i + hi + 1 < len(x) and j + hi + 1 < len(y) and same(x[i + hi + 1], y[j + hi + 1], names):
                    hi += 1
                if lo + hi + 1 >= most and lo >= back:
                    out.append((j, " ".join(f"{'xv'[v]}{a}->{b}" for (v, a), b in sorted(names.items()) if a != b)))
        if out:
            break
    return out


class Migration:
    def __init__(self, old, new, log):
        self.o, self.n, self.log = old, new, log
        self.m = emparejar.Match(old, new)
        self.votes = defaultdict(Counter)   # dirección de dato vieja -> nueva, según cada instrucción emparejada
        for a, b in self.m.pair.items():
            lines, tb = self.m.lines(a), new.track(b)
            for i, at in old.data_refs(a):
                if i in lines and tb[lines[i]][2] is not None:
                    self.votes[at][tb[lines[i]][2]] += 1

    def fn(self, a):
        if a not in self.m.pair:
            raise Pendiente("función sin pareja", "; ".join(f"0x{b:x} {s:.2f} ({ev})" for s, b, ev in self.m.candidates.get(a, [])))
        return self.m.pair[a]

    @functools.lru_cache(None)
    def tramo(self, lo, hi):
        """Todas las instrucciones entre dos posiciones de la lista de funciones viejas, y las de entre sus parejas: (viejas, nuevas, i -> j)."""
        def code(v, es):
            return sorted((t for e in es for t in v.track(e)), key=lambda t: t[0])
        p, q = (self.n.order.index(self.m.pair[self.o.order[k]]) for k in (lo, hi))
        a, b = code(self.o, self.o.order[lo + 1:hi]), code(self.n, self.n.order[p + 1:q])
        return a, b, dict(emparejar.align([a64.normalize(w) for _, w, _ in a], [a64.normalize(w) for _, w, _ in b]))

    def around(self, e):
        """El tramo de una función sin pareja (el compilador la partió o la unió a otra): entre las dos funciones iguales más cercanas."""
        o, same = self.o.order, lambda a: a in self.m.pair and self.o.norm(a) == self.n.norm(self.m.pair[a])
        k = o.index(e)
        lo = next((i for i in range(k - 1, -1, -1) if same(o[i])), None)
        hi = next((i for i in range(k + 1, len(o)) if same(o[i])), None)
        if lo is None or hi is None or self.m.pair[o[lo]] >= self.m.pair[o[hi]]:
            self.fn(e)   # Pendiente, con sus candidatas
        return self.tramo(lo, hi)

    def pc(self, pc, back=0):
        """Instrucción vieja -> (nueva, contexto): lo que la rodea que sigue igual, y los registros que han cambiado."""
        e, i = self.o.owner[pc]
        whole = e in self.m.pair
        a, b, lines = (self.o.track(e), self.n.track(self.m.pair[e]), self.m.lines(e)) if whole else self.around(e)
        if not whole:
            i = next(k for k, t in enumerate(a) if t[0] == pc)
        where = f"0x{b[0][0]:x}" if b else "ningún sitio"
        x, y = ([a64.normalize(w) for _, w, _ in t] for t in (a, b))
        near = [d for d in range(-8, 9) if 0 <= i + d < len(x)]
        callee = lambda t, k: a64.branch_target(t[k][1], t[k][0]) if a64.is_bl(t[k][1]) else None
        to = self.m.pair.get(callee(a, i), callee(a, i) and -1)   # -1: llama a una función sin pareja
        j = lines.get(i)
        ctx = 0 if j is None else sum(lines.get(i + d) == j + d for d in near) / len(near)
        if j is not None and ctx < CONTEXTO and to:
            # Los argumentos cambiaron de orden: vale si es la k-ésima de n llamadas a la misma función en las dos versiones.
            p, q = [k for k in range(len(a)) if callee(a, k) == callee(a, i)], [k for k in range(len(b)) if callee(b, k) == to]
            if ctx >= 0.5 and len(p) == len(q) and j in q and p.index(i) == q.index(j):
                return b[j][0], f"{ctx:.2f}, llamada {p.index(i) + 1} de {len(p)} a la misma función"
        if j is None or not whole:
            # Un bloque movido, o una alineación sin una función que la respalde: el patrón tiene que salir una vez y nada más.
            found = movida(x, y, i, lambda k: callee(b, k) == to, back)
            if len(found) != 1 or j not in (None, found[0][0]):
                close = [lines[i + d] - d for d in near if i + d in lines]
                raise Pendiente(f"la instrucción no tiene pareja en {where}: su patrón sale {len(found)} veces",
                                " ".join(f"0x{b[k][0]:x}" for k, _ in found) or (f"cerca de 0x{b[min(max(close[0], 0), len(b) - 1)][0]:x}" if close else ""))
            return b[found[0][0]][0], "patrón único" + (f", registros {found[0][1]}" if found[0][1] else "")
        if ctx < CONTEXTO or any(lines.get(i - d) != j - d for d in range(back + 1)):
            raise Pendiente(f"contexto {ctx:.2f} en {where}", f"0x{b[j][0]:x}")
        return b[j][0], f"{ctx:.2f}"

    def address(self, at):
        v = self.votes.get(at)
        if not v:   # solo la usan funciones sin pareja
            v = Counter()
            for e, k in self.o.xrefs.get(at, []):
                try:
                    f, i = self.n.owner[self.pc(self.o.track(e)[self.o.data_refs(e)[k][0]][0])[0]]
                    v[self.n.track(f)[i][2]] += 1
                except Pendiente:
                    pass
        if not v or None in v:
            raise Pendiente("ninguna referencia emparejada")
        (new, k), total = v.most_common(1)[0], sum(v.values())
        if k < 0.95 * total:
            raise Pendiente(f"las referencias no coinciden ({k} de {total})", " ".join(f"0x{a:x}:{c}" for a, c in v.most_common(4)))
        return new, f"{k} de {total} referencias"

    def dato(self, spec):
        """Los que se alcanzan siguiendo punteros se siguen igual, comprobando que cada casilla es la misma."""
        ref = spec["refs"][0]
        tail = ref[ref.rindex("#"):]
        path = tail[min([tail.index(c) for c in "+*" if c in tail], default=len(tail)):]
        if "*" not in path:
            try:
                new, ev = self.address(spec["addr"])
            except Pendiente as disagreement:
                # El seguimiento lineal de registros puede atribuir un acceso de otra rama al dato.
                # En ese caso, exigir que las referencias declaradas en el target coincidan.
                selected = set()
                for ref in spec["refs"]:
                    old_fn, index = ref.rsplit("#", 1)
                    if not index.isdigit() or self.o.data(ref) != spec["addr"]:
                        continue
                    old_entry = self.o.fn(old_fn)
                    i, _ = self.o.data_refs(old_entry)[int(index)]
                    pc, _, _ = self.o.track(old_entry)[i]
                    try:
                        matched, _ = self.pc(pc)
                    except Pendiente:
                        continue
                    fn, i = self.n.owner[matched]
                    if (addr := self.n.track(fn)[i][2]) is not None:
                        selected.add((fn, addr))
                addresses = {addr for _, addr in selected}
                if len(addresses) != 1 or len(selected) < 2:
                    raise disagreement
                new, ev = addresses.pop(), f"{len(selected)} referencias declaradas en el target"
            refs = self.n.data_names(new)
            if not refs:
                raise Pendiente("sin referencias directas en la versión nueva", hex(new))
            return {"refs": refs}, new, ev
        base = self.o.data(ref[:-len(path)])
        at, (to, ev) = base, self.address(base)
        new_base = to
        for op in path.replace("*", " * ").replace("+", " +").split():
            if op == "*" and self.o.img.read(at - 8, 8) != self.n.img.read(to - 8, 8):
                raise Pendiente(f"la casilla anterior a 0x{at:x} ha cambiado en 0x{to:x}")
            at, to = self.o.follow(at, op), self.n.follow(to, op)
        return {"refs": [r + path for r in self.n.data_names(new_base)]}, to, ev + ", siguiendo punteros"

    def campo(self, spec):
        got, refs, why = set(), [], []
        for r in spec["refs"]:
            site, sep, k = next((r.partition(c) for c in "+." if c in r), (r, "", ""))
            site, _, back = site.partition("-")
            try:
                new, ctx = self.pc(self.o.site(site)[0], int(back or 0))
                name = self.n.site_name(new) + (back and "-" + back) + sep + k
                got.add(self.n.field(name))
                refs.append(name), why.append(ctx)
            except (Pendiente, NoResuelto) as e:
                why.append(f"descartada ({e})")
        if len(got) != 1:
            raise Pendiente("; ".join(why) if not got else f"las referencias no coinciden: {got}")
        v = got.pop()
        return {"refs": refs}, v, "contexto " + ", ".join(why) + (f"; CAMBIA de {spec['valor']:#x} a {v:#x}" if v != spec["valor"] else "")

    def punto(self, spec):
        pc = self.o.site(spec["ref"])[0]
        try:
            new, ctx = self.pc(pc)
        except Pendiente:
            # Ghidra puede separar un bloque cuyo código sigue siendo idéntico.
            e, i = self.o.owner[pc]
            ops = self.o.norm(e)
            radius = 8
            if i < radius or i + radius >= len(ops):
                raise
            window = ops[i - radius:i + radius + 1]

            def matches(v):
                found = []
                for f in v.order:
                    norm = v.norm(f)
                    track = v.track(f)
                    for j in range(radius, len(norm) - radius):
                        if norm[j] != window[radius] or norm[j - radius:j + radius + 1] != window:
                            continue
                        # Los rangos de una función de Ghidra pueden tener huecos.
                        if track[j + radius][0] - track[j - radius][0] == 8 * radius:
                            found.append(track[j][0])
                return found

            if matches(self.o) != [pc] or len(candidates := matches(self.n)) != 1:
                raise
            new, = candidates
            old_word = self.o.track(e)[i][1]
            if a64.is_bl(old_word):
                f, j = self.n.owner[new]
                word = self.n.track(f)[j][1]
                if self.m.pair.get(a64.branch_target(old_word, pc)) != a64.branch_target(word, new):
                    raise
            ctx = "patrón único en ambas versiones"
        return {"ref": self.n.site_name(new)}, new + (4 if spec.get("tras") else 0), f"contexto {ctx}"


def guarantee(M, spec, accepted):
    new = {"nota": spec.get("nota", ""), "funciones": [], "datos": []}
    for f in spec.get("funciones", []):
        e = M.fn(M.o.fn(f))
        if M.n.sigs[e] != M.o.sigs[M.o.fn(f)] and not accepted:
            raise Pendiente(f"la función {f} es otra en 0x{e:x}")
        new["funciones"].append(M.n.unique_sig(e))
    for d in spec.get("datos", []):
        ref, n, h = d.rsplit(":", 2)
        at, _ = M.address(M.o.data(ref))
        got = hashlib.sha256(M.n.img.read(at, int(n))).hexdigest()[:16]
        if got != h and not accepted:
            raise Pendiente(f"los {n} bytes de 0x{at:x} han cambiado")
        refs = M.n.data_names(at, 1)
        if not refs:
            raise Pendiente("sin referencias únicas para los datos de la garantía", hex(at))
        new["datos"].append(f"{refs[0]}:{n}:{got}")
    return new


def migrate(old_toml, old, new, version, manual, log):
    doc, (o_so, o_gen, o_assets, o_java), (n_so, n_gen, n_assets, n_java) = target.load_toml(old_toml), old, new
    M = Migration(emparejar.Version(o_so, o_gen), emparejar.Version(n_so, n_gen), log)
    data = M.n.img.data
    out = {"target": {"version": version, "file": doc["target"]["file"], "sha256": target.sha256(n_so), "size": len(data)}}
    pend, hand, done = [], [], Counter()
    hook_names = manual.get("renombrar_enganches", {})
    names = [hook_names.get(name, name) for name in doc["enganches"]]
    if hook_names.keys() - doc["enganches"].keys() or len(set(names)) != len(names):
        raise ValueError("renombrar_enganches contiene un nombre ausente o duplicado")

    def entry(sec, name, spec, move):
        """move(spec) -> (referencias nuevas, valor, evidencia). Lo resuelto a mano manda; si no hace falta, se avisa."""
        fix = manual.get(sec, {}).get(name)
        try:
            refs, value, ev = move(spec, fix)
            log.append((sec, name, spec.get("addr", spec.get("valor", spec.get("id"))), value, "a mano" if fix else "solo", ev))
            if fix:
                hand.append((sec, name, fix.get("motivo", "")))
            else:
                done[sec] += 1
            keep = {k: spec[k] for k in ("nota", "tras", "destino") if k in spec}
            new_name = hook_names.get(name, name) if sec == "enganches" else name
            out.setdefault(sec, {})[new_name] = {**keep, **refs, **({} if value is None else {"valor" if sec == "campos" else "id" if sec == "frases" else "addr": value})}
        except (Pendiente, NoResuelto) as e:
            pend.append((sec, name, spec.get("addr", spec.get("valor", spec.get("id", 0))), str(e), getattr(e, "candidates", "")))

    def m_fn(spec, fix):
        e = fix["addr"] if fix else M.fn(spec["addr"])
        return target.fn_spec(M.n, e), e, "a mano" if fix else " ".join(str(x) for x in M.m.why[spec["addr"]])

    def m_site(spec, fix):
        if not fix:
            return M.punto(spec)
        return {"ref": M.n.site_name(fix["addr"] - (4 if spec.get("tras") else 0))}, fix["addr"], ""

    def m_phrase(spec, fix):
        first = out.get("campos", {}).get("kPhraseFirst", {}).get("valor", 0)
        if fix:
            return {"en": target.phrase_hash(texts[fix["id"] - first])}, fix["id"], ""
        c = [first + i for i, t in enumerate(texts) if t is not None and target.phrase_hash(t) == spec["en"]]
        if len(c) > 1 and "k" not in spec:
            raise Pendiente(f"el hash de frase sale {len(c)} veces", " ".join(map(hex, c)))
        if len(c) <= spec.get("k", 0):
            was = old_texts[spec["id"] - doc["campos"]["kPhraseFirst"]["valor"]] or b""
            near = sorted(((SequenceMatcher(None, was, t).ratio(), first + i, t) for i, t in enumerate(texts) if t), reverse=True)[:3]
            raise Pendiente(f"ya no está el texto {was[:60]!r}", "; ".join(f"{i:#x} {r:.2f} {t[:60]!r}" for r, i, t in near))
        return {"en": spec["en"], **({"k": spec["k"]} if "k" in spec else {})}, c[spec.get("k", 0)], f"mismo texto, {len(c)} veces"

    for name, spec in doc["functions"].items():
        entry("functions", name, spec, m_fn)
    for name, spec in doc["datos"].items():
        entry("datos", name, spec, lambda s, fix: ({"refs": M.n.data_names(fix["addr"])}, fix["addr"], "") if fix else M.dato(s))
    for name, spec in doc["campos"].items():
        entry("campos", name, spec, lambda s, fix: ({"refs": [M.n.site_name(p) for p in fix["sitios"]]}, fix["valor"], "") if fix else M.campo(s))
    for sec in ("puntos", "enganches"):
        for name, spec in doc[sec].items():
            entry(sec, name, spec, m_site)
    texts, old_texts = target.phrases(n_assets), target.phrases(o_assets)
    for name, spec in doc["frases"].items():
        entry("frases", name, spec, m_phrase)
    for name, spec in doc["garantias"].items():
        entry("garantias", name, spec, lambda s, fix: (guarantee(M, s, bool(fix)), None, "revisada" if fix else "sin cambios"))
    # Java: un campo da su valor inicial; un método que hace algo más conserva el valor leído a mano mientras su código no cambie.
    was, now, values = java_target.methods(o_java, M.o.img.data), java_target.methods(n_java, data), {}
    fix = manual.get("java", {})
    for k in sorted(was.keys() | now.keys()):
        how, v = now.get(k, ("no existe", None))
        if how == "cuerpo":
            twin = k if was.get(k) == now[k] else next((t for t in was if was[t] == now[k] and t.split()[-1] == k.split()[-1]), None)
            v = doc["java"]["valores"].get(twin, 0)   # twin: el mismo método, o uno que ya había con la misma firma y el mismo código
            if twin is None:
                if k not in fix:
                    pend.append(("java", k, v, "método nuevo o con otro código", "leer en " + n_java))
                    continue
                v = fix[k]["valor"]
                hand.append(("java", k, fix[k].get("motivo", "")))
        if v:
            values[k] = v
        if v or was.get(k) != now.get(k):
            log.append(("java", k, doc["java"]["valores"].get(k, 0), v, "a mano" if k in fix else "solo", how))
    out["java"] = {"valores": values}
    out["stops"] = doc["stops"]
    # Funciones calientes. Las entradas que no son una función de Ghidra (trozos a los que se salta) van por su instrucción.
    hot, lost = [], 0
    for h in doc["hot"]["fn"]:
        a = h["addr"]
        b = M.m.pair.get(a)
        if b is None and a not in M.o.fs and a in M.o.owner:
            try:
                b = M.pc(a)[0]
            except Pendiente:
                pass
        if b is None:
            lost += 1
            continue
        try:
            spec = target.fn_spec(M.n, b) if b in M.n.fs else {}
        except NoResuelto:
            spec = {}
        hot.append({**spec, "addr": b, "count": h["count"]})
    out["hot"] = {"fn": hot}
    unused = [f"{s}.{n}" for s, b in manual.items() for n in b if s in out and s != "java" and not any(h[:2] == (s, n) for h in hand)]
    return out, M, pend, hand, done, lost, unused


def main(a):
    opts = {k: v for k, _, v in (x[2:].partition("=") for x in a if x.startswith("--"))}
    a = [x for x in a if not x.startswith("--")]
    if len(a) != 8 or not {"version", "java-vieja", "java-nueva"} <= opts.keys():
        sys.exit(__doc__)
    t0 = time.time()
    manual = target.load_toml(opts["manual"]) if os.path.exists(opts.get("manual", "")) else {}
    log = []
    doc, M, pend, hand, done, lost, unused = migrate(a[0], (a[1], a[2], a[3], opts["java-vieja"]), (a[5], a[6], a[7], opts["java-nueva"]), opts["version"], manual, log)
    m, gen = M.m, a[6]
    with open(gen + "/emparejamiento.tsv", "w") as f:
        f.write("vieja\tnueva\tmétodo\tpuntaje\tevidencia\n")
        for e in M.o.order:
            if e in m.pair:
                f.write(f"0x{e:x}\t0x{m.pair[e]:x}\t{m.why[e][0]}\t{m.why[e][1]:.2f}\t{m.why[e][2]}\n")
            else:
                c = m.candidates.get(e, [])
                f.write(f"0x{e:x}\t-\tsin pareja\t{c[0][0] if c else 0:.2f}\t" + "; ".join(f"0x{b:x} {s:.2f}: {ev}" for s, b, ev in c) + "\n")
    hx = lambda v: "-" if v is None else hex(v) if isinstance(v, int) and v >= 0 else str(v)
    with open(gen + "/migracion.tsv", "w") as f:
        f.write("clase\tnombre\tvieja\tnueva\tcómo\tevidencia\n")
        f.writelines(f"{s}\t{n}\t{hx(x)}\t{hx(y)}\t{how}\t{ev}\n" for s, n, x, y, how, ev in log)
    with open(gen + "/revision.tsv", "w") as f:
        f.write("clase\tnombre\tvieja\tpor qué\tcandidatas\n")
        f.writelines(f"{s}\t{n}\t{hx(v)}\t{w}\t{c}\n" for s, n, v, w, c in pend)
    how = Counter(w[0] for w in m.why.values())
    print(f"funciones: {len(M.o.fs)} viejas, {len(M.n.fs)} nuevas, {len(m.pair)} emparejadas ({', '.join(f'{k} {v}' for k, v in how.most_common())})")
    print(f"           {len(M.o.fs) - len(m.pair)} sin pareja, de ellas {len(m.candidates)} con candidata por debajo de {emparejar.UMBRAL}")
    print(f"calientes: {len(doc['hot']['fn'])} de {len(doc['hot']['fn']) + lost}")
    print(f"entradas resueltas solas: {sum(done.values())} ({', '.join(f'{k} {v}' for k, v in done.items())})")
    print(f"resueltas a mano: {len(hand)} ({manual.get('revision', {}).get('minutos', '?')} min en total){''.join(chr(10) + f'  {s}.{n}: {w}' for s, n, w in hand)}")
    for s, n, _, _, _, ev in log:
        if s == "enganches" and "registros" in ev:
            print(f"AVISO: alrededor de {s}.{n} cambian registros ({ev}): los que use su función tienen que salir de [campos] (.rd, .rn, .rm)")
    for u in unused:
        print(f"AVISO: {u} está en {opts['manual']} y no existe en el target")
    print(f"{time.time() - t0:.0f} s")
    if pend:
        print(f"PENDIENTES DE REVISAR: {len(pend)} ({gen}/revision.tsv)")
        for s, n, v, w, c in pend:
            print(f"  {s}.{n} ({hx(v)}): {w}{' -> ' + c if c else ''}")
        sys.exit(3)
    write_toml(doc, a[4])
    print(f"escrito {a[4]}")


if __name__ == "__main__":
    main(sys.argv[1:])
