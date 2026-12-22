"""a64.py — lo justo de AArch64 para resolver un target por firma (target.py, migrar.py).

  Image          direcciones virtuales -> bytes, y punteros relocados (.got, .data.rel.ro, tablas)
  normalize()    una instrucción sin lo que cambia al moverse el código o crecer una estructura
  track()        recorre una función siguiendo los registros: qué dirección absoluta calcula, lee o escribe cada instrucción
"""
import bisect
import struct

NORM_FIXED = [   # (máscara, valor, bits que se conservan)
    (0x7C000000, 0x14000000, 0xFC000000),   # b, bl
    (0xFF000000, 0x54000000, 0xFF00001F),   # b.cond
    (0x7E000000, 0x34000000, 0xFF00001F),   # cbz, cbnz
    (0x7E000000, 0x36000000, 0xFFF8001F),   # tbz, tbnz
    (0x1F000000, 0x10000000, 0x9F00001F),   # adr, adrp
    (0x3B000000, 0x18000000, 0xFF00001F),   # ldr literal
]


def normalize(w, imm=True):
    """imm=True quita también el desplazamiento de add/sub/ldr/str/ldp: es lo que puede cambiar con la estructura."""
    for mask, val, keep in NORM_FIXED:
        if w & mask == val:
            return w & keep
    if imm:
        if w & 0x1F000000 == 0x11000000 and w >> 22 & 3 < 2:            # add, sub con inmediato (no las de bits)
            return w if w >> 31 == 0 or w & 31 == 31 and w >> 29 & 1 else w & ~0x7FFC00   # los de 32 bits son cuentas, no punteros
        if w & 0x3B000000 == 0x39000000:                                 # ldr, str con inmediato
            return w & ~0x3FFC00
        if w & 0x3B200000 == 0x38000000:                                 # ldur, stur, pre y post
            return w & ~0x1FF000
        if w & 0x3A000000 == 0x28000000:                                 # ldp, stp
            return w & ~0x3F8000
    return w


def same_shape(a, b):
    """Iguales salvo el inmediato de un movz, ccmp o add/sub/cmp de 32 bits: una cuenta que cambió de valor."""
    for mask, val, imm in ((0x7F800000, 0x52800000, 0x1FFFE0), (0x7FE00C00, 0x7A400800, 0x1F0000), (0x1F800000, 0x11000000, 0x3FFC00)):
        if a & mask == val:
            return a & ~imm == b & ~imm
    return a == b


def regs(w):
    """Los registros que nombra una instrucción: [(bit donde empieza, si es de vectores)]. Las de SIMD, ninguno: se comparan enteras."""
    if w & 0x7C000000 == 0x14000000 or w & 0xFF000000 == 0x54000000:     # b, bl, b.cond
        return []
    if w & 0x7C000000 == 0x34000000 or w & 0x1F000000 == 0x10000000 or w & 0x1F800000 == 0x12800000:   # cbz, tbz, adr, adrp, movz...
        return [(0, 0)]
    if w & 0xFE000000 == 0xD6000000:                                     # br, blr, ret
        return [(5, 0)]
    if w & 0x1C000000 == 0x10000000:                                     # con inmediato; extr lleva dos
        return [(0, 0), (5, 0)] + [(16, 0)] * (w & 0x1F800000 == 0x13800000)
    v = w >> 26 & 1
    if w & 0x3B000000 == 0x18000000:
        return [(0, v)]
    if w & 0x0A000000 == 0x08000000:                                     # memoria
        return [(0, v), (5, 0)] + [(10, v)] * (w & 0x3A000000 == 0x28000000) + [(16, 0)] * (w & 0x3B200C00 == 0x38200800)
    if w & 0x1FE00000 == 0x1A400000:                                     # ccmp
        return [(5, 0)] + [(16, 0)] * (not w >> 11 & 1)
    if w & 0x0E000000 == 0x0A000000:                                     # con registros
        return [(0, 0), (5, 0)] + [(16, 0)] * (w & 0x5FE00000 != 0x5AC00000) + [(10, 0)] * (w & 0x1F000000 == 0x1B000000)   # rev, clz: sin rm
    if w & 0x5F000000 == 0x1F000000:                                     # fmadd...
        return [(0, 1), (5, 1), (10, 1), (16, 1)]
    if w & 0x5F200000 == 0x1E200000:
        if w >> 10 & 63 == 0:                                            # entre xN y sN
            to_v = w >> 16 & 7 in (2, 3, 7)
            return [(0, to_v), (5, not to_v)]
        if w >> 10 & 7 == 4:                                             # fmov con inmediato
            return [(0, 1)]
        if w >> 10 & 15 == 8:                                            # fcmp; con cero, uno solo
            return [(5, 1)] + [(16, 1)] * (not w >> 3 & 1)
        return [(0, 1)] * (w >> 10 & 3 != 1) + [(5, 1)] + [(16, 1)] * (w >> 10 & 3 != 0)
    return []


def renamed(a, b, names):
    """¿Es b la misma instrucción que a con otros registros? names, (vector, viejo) -> nuevo, uno a uno, se amplía si lo es."""
    ra = regs(a)
    mask = sum(31 << s for s, _ in ra)
    if a & ~mask != b & ~mask or ra != regs(b):
        return False
    new = dict(names)
    for s, v in ra:
        x, y = (bool(v), a >> s & 31), b >> s & 31
        if new.setdefault(x, y) != y or not v and (x[1] == 31) != (y == 31):
            return False
    if len({(v, y) for (v, _), y in new.items()}) != len(new):
        return False
    names.update(new)
    return True


def sext(v, bits):
    return v - (1 << bits) if v >> (bits - 1) & 1 else v


def branch_target(w, pc):
    if w & 0x7C000000 == 0x14000000:
        return pc + 4 * sext(w & 0x3FFFFFF, 26)
    if w & 0xFF000000 == 0x54000000 or w & 0x7E000000 == 0x34000000:
        return pc + 4 * sext(w >> 5 & 0x7FFFF, 19)
    if w & 0x7E000000 == 0x36000000:
        return pc + 4 * sext(w >> 5 & 0x3FFF, 14)
    return None


def is_bl(w):
    return w & 0xFC000000 == 0x94000000


def operand(w):
    """El desplazamiento de una instrucción de memoria (con el estiramiento de 2.º operando en ldp: el del primero), o
    el inmediato de add/sub/cmp/ccmp, movz o movn, o 1 << n en un add con lsl #n. None si no tiene."""
    if w & 0x3B000000 == 0x39000000:
        size = w >> 30 | (4 if w & 0x04800000 == 0x04800000 else 0)      # v: 128 bits
        return (w >> 10 & 0xFFF) << size
    if w & 0x3B200000 == 0x38000000:
        return sext(w >> 12 & 0x1FF, 9)
    if w & 0x3A000000 == 0x28000000:
        scale = 2 + (w >> 30) if w >> 26 & 1 else 2 + (w >> 31)
        return sext(w >> 15 & 0x7F, 7) << scale
    if w & 0x1F000000 == 0x11000000 and w >> 22 & 3 < 2:
        return (w >> 10 & 0xFFF) << (12 if w >> 22 & 1 else 0)
    if w & 0x7F800000 == 0x52800000:
        return (w >> 5 & 0xFFFF) << 16 * (w >> 21 & 3)
    if w & 0x7FE00C00 == 0x7A400800:                                     # ccmp, ccmn con inmediato
        return w >> 16 & 31
    if w & 0x1FE00000 == 0x0B000000 and w >> 31:                         # add x, x, x, lsl #n: el tamaño del elemento
        return 1 << (w >> 10 & 63)
    if w & 0x7F800000 == 0x12800000:
        return ~((w >> 5 & 0xFFFF) << 16 * (w >> 21 & 3))
    return None


class Image:
    def __init__(self, path):
        self.data = d = open(path, "rb").read()
        phoff, shoff = struct.unpack_from("<QQ", d, 0x20)
        phsize, phnum, shsize, shnum = struct.unpack_from("<HHHH", d, 0x36)
        self.loads, self.execs = [], []
        for i in range(phnum):
            t, flags, off, va, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", d, phoff + i * phsize)
            if t == 1:
                self.loads.append((va, off, filesz))
                if flags & 1:
                    self.execs.append((va, va + filesz))
        self.ptrs = {}   # dirección relocada -> puntero que contiene (solo los que apuntan dentro del .so)

    def load_relocs(self, tsv, symbols=()):
        """relocs.tsv (tools/relocdump): relativas y, con symbols (nombre -> valor), las que llevan un símbolo propio."""
        symbols = dict(symbols)
        for line in open(tsv):
            f = line.rstrip("\n").split("\t")
            if f[2] == "R_AARCH64_RELATIVE":
                self.ptrs[int(f[1], 16)] = int(f[4], 16)
            elif f[3].split("@")[0] in symbols:
                self.ptrs[int(f[1], 16)] = symbols[f[3].split("@")[0]] + int(f[4], 16)
        return self

    def read(self, va, n):
        for v, o, sz in self.loads:
            if v <= va and va + n <= v + sz:
                return self.data[o + va - v:o + va - v + n]
        raise ValueError(f"0x{va:x} fuera de los PT_LOAD")

    def words(self, lo, hi):
        return struct.unpack(f"<{(hi - lo) // 4}I", self.read(lo, (hi - lo) // 4 * 4))


def track(img, ranges):
    """[(pc, palabra, dirección absoluta o None)] en orden. Recorrido lineal, sin seguir saltos: en un punto al que se llega
    por dos caminos puede equivocarse de registro, pero siempre igual, y quien lo usa contrasta varias referencias."""
    out = []
    for lo, hi in sorted(ranges):
        reg, pc = {}, lo - 4
        for w in img.words(lo, hi):
            pc += 4
            rd, rn, at = w & 31, w >> 5 & 31, None
            if w & 0x7C000000 == 0x14000000:                             # b, bl
                if w >> 31:
                    for r in range(19):
                        reg.pop(r, None)
            elif w & 0xFFFFFC1F == 0xD63F0000:                           # blr
                for r in range(19):
                    reg.pop(r, None)
            elif w & 0x1C000000 == 0x14000000:                           # resto de saltos y de sistema
                if w & 0xFFF00000 == 0xD5300000:                         # mrs
                    reg.pop(rd, None)
            elif w & 0x9F000000 == 0x90000000:                           # adrp
                reg[rd] = (pc & ~0xFFF) + (sext((w >> 5 & 0x7FFFF) << 2 | w >> 29 & 3, 21) << 12)
            elif w & 0x9F000000 == 0x10000000:                           # adr
                at = reg[rd] = pc + sext((w >> 5 & 0x7FFFF) << 2 | w >> 29 & 3, 21)
            elif w & 0xFF800000 == 0x91000000 and rn in reg:             # add x, x, #imm
                at = reg[rd] = reg[rn] + operand(w)
            elif w & 0x7F800000 == 0x52800000:                           # movz
                reg[rd] = operand(w)
            elif w & 0x7F800000 == 0x72800000 and rd in reg:             # movk
                sh = 16 * (w >> 21 & 3)
                reg[rd] = reg[rd] & ~(0xFFFF << sh) | (w >> 5 & 0xFFFF) << sh
            elif w & 0xFF20FC00 == 0x8B000000 and rn in reg and w >> 16 & 31 in reg:   # add x, x, x
                at = reg[rd] = reg[rn] + reg[w >> 16 & 31]
            elif w & 0xFFE00000 == 0x8B000000 and rn in reg and rd != 31:   # add x, base, índice, lsl #n: cuenta como el elemento 0
                reg[rd] = reg[rn]
            elif w & 0xFFE0FFE0 == 0xAA0003E0 and w >> 16 & 31 in reg:   # mov x, x
                reg[rd] = reg[w >> 16 & 31]
            elif w & 0x0A000000 == 0x08000000:                           # memoria
                load = w >> 22 & 1
                if w & 0x3B000000 == 0x39000000 or w & 0x3B200C00 == 0x38000000 or w & 0x3A000000 == 0x28000000 and w >> 23 & 3 in (0, 2):
                    if rn in reg:
                        at = reg[rn] + operand(w)
                elif w & 0x3B200C00 == 0x38200800 and rn in reg and w >> 16 & 31 in reg and w >> 13 & 3 != 2:
                    at = reg[rn] + reg[w >> 16 & 31]                     # [base, índice] (lsl #0 o extendido)
                elif w & 0x3B200400 == 0x38000400 or w & 0x3A000000 == 0x28000000:
                    reg.pop(rn, None)                                    # pre y post
                vector, sz = w >> 26 & 1, w >> 30
                if w & 0x3A000000 == 0x28000000:
                    if load and not vector:
                        reg.pop(rd, None), reg.pop(w >> 10 & 31, None)
                elif not vector and (load or w >> 23 & 1):
                    reg.pop(rd, None)
                    if w & 0xFFC00000 == 0xF9400000 and at in img.ptrs:
                        reg[rd] = img.ptrs[at]                           # puntero constante (GOT)
            elif w & 0x0E000000 != 0x0E000000:                           # aritmética entera; la de vectores no toca xN
                reg.pop(rd, None)
            elif w & 0x5F20FC00 == 0x1E200000 and w >> 16 & 7 in (0, 1, 6):   # fcvt*, fmov a xN
                reg.pop(rd, None)
            out.append((pc, w, at))
    return out
