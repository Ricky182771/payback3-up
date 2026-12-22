"""emparejar.py — qué función de una versión del .so es cuál en otra, y qué instrucción es cuál dentro de ellas.

El enlazador deja las funciones en el mismo orden en las dos versiones, así que se alinean las dos listas enteras:
  1. exportadas y nombres de assert;  2. firma exacta (target.fingerprint) y 3. firma sin desplazamientos, en orden;
  4. en los huecos que quedan, por puntaje: parecido de las instrucciones, llamadas, datos y textos que usan, y orden.
Cada pareja lleva método, puntaje (0..1) y evidencia. Lo que no llega a UMBRAL queda como candidata para revisar.
"""
from collections import Counter, defaultdict
from difflib import SequenceMatcher

import a64
import target

UMBRAL = 0.80


class Version(target.Resolver):
    def __init__(self, so, gen):
        super().__init__(so, gen)
        self.order = sorted(self.fs)

    def calls(self, e):
        return [(i, a64.branch_target(w, pc)) for i, (pc, w, _) in enumerate(self.track(e)) if a64.is_bl(w)]

    def strings(self, e):
        out = set()
        for _, at in self.data_refs(e):
            try:
                s = self.img.read(at, 64).split(b"\0")[0]
            except ValueError:
                continue
            if len(s) >= 5 and all(32 <= c < 127 for c in s):
                out.add(s)
        return out


def align(a, b):
    """Parejas (i, j) de instrucciones iguales, en orden. Un hueco del mismo largo en las dos se empareja uno a uno si solo
    cambia el valor de una constante."""
    sm = SequenceMatcher(None, a, b, autojunk=len(a) > 6000)
    out, i0, j0 = [], 0, 0
    for i, j, n in sm.get_matching_blocks():
        if i - i0 == j - j0:
            out += [(i0 + k, j0 + k) for k in range(i - i0) if a64.same_shape(a[i0 + k], b[j0 + k])]
        out += [(i + k, j + k) for k in range(n)]
        i0, j0 = i + n, j + n
    return out


class Match:
    def __init__(self, old, new):
        self.old, self.new = old, new
        self.pair, self.why, self.aligned = {}, {}, {}   # vieja -> nueva;  vieja -> (método, puntaje, evidencia)
        self.back = {}
        self.run()

    def put(self, a, b, how, score, ev=""):
        if a in self.pair or b in self.back:
            return False
        self.pair[a], self.back[b], self.why[a] = b, a, (how, score, ev)
        return True

    def lines(self, a):
        if a not in self.aligned:
            x, y = self.old.norm(a), self.new.norm(self.pair[a])
            self.aligned[a] = {i: i for i in range(len(x))} if x == y else dict(align(x, y))
        return self.aligned[a]

    def in_order(self, key_old, key_new, how, score):
        """Alinea las dos listas de funciones por una clave, entre los anclajes que ya hay."""
        for lo, hi in self.gaps():
            x = [key_old[e] for e in lo]
            y = [key_new[e] for e in hi]
            for i, j, n in SequenceMatcher(None, x, y, autojunk=False).get_matching_blocks():
                for k in range(n):
                    self.put(lo[i + k], hi[j + k], how, score)

    def gaps(self):
        """Tramos sin emparejar entre dos anclajes consecutivos que respetan el orden."""
        pos = {e: i for i, e in enumerate(self.new.order)}
        chain, last = [], -1
        pairs = [(i, pos[self.pair[e]]) for i, e in enumerate(self.old.order) if e in self.pair]
        # Cadena creciente más larga: una pareja fuera de orden no debe partir los tramos.
        import bisect
        tails, idx, prev = [], [], []
        for n, (_, j) in enumerate(pairs):
            k = bisect.bisect_left(tails, j)
            if k == len(tails):
                tails.append(j), idx.append(n)
            else:
                tails[k], idx[k] = j, n
            prev.append(idx[k - 1] if k else -1)
        n = idx[-1] if idx else -1
        while n >= 0:
            chain.append(pairs[n])
            n = prev[n]
        chain = [(-1, -1)] + chain[::-1] + [(len(self.old.order), len(self.new.order))]
        out = []
        for (i0, j0), (i1, j1) in zip(chain, chain[1:]):
            lo = [e for e in self.old.order[i0 + 1:i1] if e not in self.pair]
            hi = [e for e in self.new.order[j0 + 1:j1] if e not in self.back]
            if lo and hi:
                out.append((lo, hi))
        return out

    def run(self):
        o, n = self.old, self.new
        for field, how in ((1, "export"), (0, "assert")):
            def names(v):
                c = Counter(f[field] for f in v.fs.values() if f[field] and (field or f[2] == "assert"))
                return {f[field]: e for e, f in v.fs.items() if c.get(f[field]) == 1}
            a, b = names(o), names(n)
            for k in a.keys() & b.keys():
                self.put(a[k], b[k], how, 1.0)
        for s, l in o.by_sig.items():   # firma única en las dos versiones
            if len(l) == 1 and len(n.by_sig.get(s, [])) == 1:
                self.put(l[0], n.by_sig[s][0], "firma", 1.0)
        self.in_order(o.sigs, n.sigs, "firma y orden", 0.98)
        loose = [{e: hash(v.norm(e)) for e in v.order} for v in (o, n)]
        self.in_order(*loose, "firma sin desplazamientos y orden", 0.95)
        self.similar()

    def votes(self):
        """Lo que dicen las funciones ya emparejadas: a qué llama cada instrucción alineada."""
        v = defaultdict(Counter)
        for a in self.pair:
            m = self.lines(a)
            tb = self.new.track(self.pair[a])
            for i, t in self.old.calls(a):
                if t in self.old.fs and t not in self.pair and i in m:
                    pc, w, _ = tb[m[i]]
                    if a64.is_bl(w) and (u := a64.branch_target(w, pc)) in self.new.fs:
                        v[t][u] += 1
        return v

    def score(self, a, b, votes):
        x, y = self.old.norm(a), self.new.norm(b)
        sm = SequenceMatcher(None, x, y, autojunk=max(len(x), len(y)) > 6000)
        if max(len(x), len(y)) > 4 * min(len(x), len(y)) or sm.quick_ratio() < 0.3:
            return 0, ""
        sim = sm.ratio()
        ca = Counter(self.pair.get(t, -1) for _, t in self.old.calls(a) if t in self.old.fs)
        cb = Counter(t for _, t in self.new.calls(b) if t in self.new.fs)
        calls = sum((ca & cb).values()) / max(1, sum(ca.values()), sum(cb.values())) if ca or cb else None
        sa, sb = self.old.strings(a), self.new.strings(b)
        strs = len(sa & sb) / max(1, len(sa | sb)) if sa or sb else None
        c = votes.get(a, Counter())
        vote = c[b] / sum(c.values()) if c else None
        parts = [(0.6, sim), (0.15, calls), (0.1, strs), (0.35, vote)]
        tot = sum(w for w, v in parts if v is not None)
        # Un parecido alto en una función de cuatro instrucciones no dice nada: cuenta el tamaño.
        s = sum(w * v for w, v in parts if v is not None) / tot * min(1, 0.7 + 0.03 * min(len(x), len(y)) + (0.3 if vote else 0))
        f = lambda v: "-" if v is None else f"{v:.2f}"
        return s, f"instrucciones {sim:.2f}, llamadas {f(calls)}, textos {f(strs)}, votos {sum(c.values())}:{f(vote)}"

    def similar(self):
        self.candidates = {}
        while True:
            votes, new = self.votes(), 0
            for lo, hi in self.gaps():
                if len(lo) * len(hi) > 4000:
                    hi_of = lambda a: [b for b in hi if b in votes.get(a, ()) or 0.5 < len(self.old.norm(a)) / max(1, len(self.new.norm(b))) < 2][:60]
                else:
                    hi_of = lambda a: hi
                found = []
                for a in lo:
                    for b in set(hi_of(a)) | {b for b in votes.get(a, ()) if b not in self.back}:
                        s, ev = self.score(a, b, votes)
                        if s > 0.4:
                            found.append((s, a, b, ev))
                found.sort(reverse=True)
                for s, a, b, ev in found:
                    if a in self.pair or b in self.back:
                        continue
                    rival = max([t for t, p, q, _ in found if (p == a) != (q == b)], default=0)
                    if s >= UMBRAL and s - rival > 0.03:
                        new += self.put(a, b, "parecido", s, ev + f", segunda {rival:.2f}")
                self.candidates.update({a: sorted([(s, b, ev) for s, p, b, ev in found if p == a and b not in self.back], reverse=True)[:3]
                                        for a in lo if a not in self.pair})
            # Un desenlace: las que no estaban en ningún hueco, por los votos de quien las llama.
            for a, c in votes.items():
                b, k = c.most_common(1)[0]
                if a not in self.pair and b not in self.back:
                    s, ev = self.score(a, b, votes)
                    if s >= UMBRAL:
                        new += self.put(a, b, "llamadas", s, ev)
                    elif s > 0.4:
                        self.candidates.setdefault(a, []).append((s, b, ev))
            if not new:
                break
        self.candidates = {a: c for a, c in self.candidates.items() if a not in self.pair and c}
