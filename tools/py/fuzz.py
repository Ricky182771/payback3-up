#!/usr/bin/env python3
"""Fuzz diferencial a 3 bandas (M2): ARM real (celular) vs Unicorn vs recompilado.

Un "caso" es un trozo de código de 1 a 3 instrucciones AArch64 (codificaciones de 32 bits):
  insn  una instrucción sin memoria ni saltos (generated/insn_list.tsv + fcvt a fp16 sintéticas)
  mem   instrucciones de memoria del .so (insn_shapes_mem.tsv) y pares LDXR/STXR sintéticos
  seq   secuencias de flujo: [fija flags][salto condicional a +8][marcador] o [fija flags][csel...]
Cada caso se ejecuta con K estados de entrada (los mismos en las 3 bandas) y se compara:
x0..x30, sp, NZCV, v0..v31, si hubo excepción, y los bloques de 16 bytes modificados de una
ventana de scratch de 64 KB que está en la MISMA dirección en las tres (WIN).

Subcomandos:
  fuzz.py cases SO GEN                         -> GEN/fuzz/cases.tsv
  fuzz.py vectors SO GEN K_insn K_mem K_seq [semilla] -> GEN/fuzz/vectors.bin (con la salida de Unicorn)
  fuzz.py asm GEN                              -> GEN/fuzz/stubs.S (stubs para el binario del celular)
  fuzz.py compare GEN vectors.bin banda.bin...  -> informe (markdown) por stdout

Formato de vectors.bin: "FZ2\\0", u32 n, u64 WIN, u32 WSIZE, u32 0, ventana inicial (WSIZE bytes),
y n registros {u32 id, u32 0, State in, Rec unicorn}. recomp.bin/celular.bin: "FZR\\0", u32 n, n x Rec.
  State = 31 x u64, sp u64, nzcv u32 (bits 31:28), fpcr u32, 32 x 16 bytes   (776 bytes)
  Rec   = u32 fault (0 ok, 1 excepción, 2 no ejecutado), u32 ndirty, State, 8 x {u32 idx, 16 bytes}
"""
import os
import random
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from oracle import Oracle, BASE  # noqa: E402

WIN = 0x30_0000_0000       # < 2^39: válida en el A15 (VA de 39 bits), en x86-64 y en Unicorn
WSIZE = 0x10000
WMID = WIN + WSIZE // 2
SEQ_OFF = 0x1000_0000      # código sintético: BASE + SEQ_OFF + 16*id (fuera del .so y del heap del oráculo)
STATE = struct.Struct("<31QQII")
STATE_SIZE = STATE.size + 512
MAXDIRTY = 8
REC_SIZE = 8 + STATE_SIZE + MAXDIRTY * 20

F32 = [0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00001, 0x7F800001,
       0x7FA00000, 0x00000001, 0x807FFFFF, 0x7F7FFFFF, 0x00800000, 0x4F000000, 0xCF000000, 0x3F000000, 0x4B000000,
       0x477FE000, 0x477FF000, 0x33800000, 0x33000000, 0x387FC000]   # los 5 últimos: bordes de fp16
F64 = [0, 1 << 63, 0x3FF0000000000000, 0xBFF0000000000000, 0x7FF0000000000000, 0xFFF0000000000000, 0x7FF8000000000000,
       0xFFF8000000000001, 0x7FF0000000000001, 0x7FF4000000000000, 1, 0x800FFFFFFFFFFFFF, 0x7FEFFFFFFFFFFFFF,
       0x0010000000000000, 0x43E0000000000000, 0xC3E0000000000000, 0x3FE0000000000000, 0x4330000000000000,
       0x40EFFC0000000000, 0x40EFFE0000000000, 0x3E70000000000000, 0x3E60000000000001]
INTS = [0, 1, 2, 0xFFFFFFFFFFFFFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7FFFFFFFFFFFFFFF, 0x8000000000000000,
        0x100000000, 0xFFFF, 0x8000, 0x7FFF, 0xFF, 0x80, 0x7F]
FEW = [0, 1, 0xFFFFFFFFFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x8000000000000000]   # estados "de pocos valores": hay igualdades

ATOMIC = re.compile(r"^((ld|st)a?l?x|ldar|stlr|cas|swp|ld(add|clr|set|eor|smax|smin|umax|umin)|st(add|clr|set|eor|smax|smin|umax|umin))")
FLAGSET = {"cmp", "cmn", "tst", "subs", "adds", "ands", "bics", "negs", "adcs", "sbcs", "fcmp", "fcmpe", "ccmp", "ccmn", "fccmp", "fccmpe"}
CONDOPS = {"csel", "csinc", "csinv", "csneg", "cset", "csetm", "cinc", "cinv", "cneg", "ccmp", "ccmn", "fccmp", "fccmpe", "fcsel"}
MARKER = "mvn x17, x17"   # el "marcador": se ve en x17 si el salto NO lo saltó

# Sintéticas: no están en el .so pero el recompilador las soporta (fcvt a fp16, tarea 0d) o
# son el uso normal de los exclusivos (un LDXR/STXR suelto no prueba nada).
SYNTH_INSN = ["fcvt h0, s1", "fcvt h31, s0", "fcvt h2, d3", "fcvt h7, d30"]
SYNTH_MEM = [
    ["ldxrb w1, [x0]", "stxrb w2, w3, [x0]"],
    ["ldaxrh w1, [x0]", "stlxrh w2, w3, [x0]"],
    ["ldxr w1, [x0]", "stxr w2, w3, [x0]"],
    ["ldaxr x1, [x0]", "stlxr w2, x3, [x0]"],
    ["ldxr x1, [x0]", "add x1, x1, #1", "stxr w2, x1, [x0]"],     # cuerpo de un contador LL/SC
    ["ldaxr w1, [x0]", "clrex", "stlxr w2, w3, [x0]"],            # clrex: el stxr debe fallar (w2 = 1)
]


# ------------------------------------------------------------------ utilidades
def assemble(lines):
    """Ensambla instrucciones AArch64 (una por línea) con clang y devuelve sus codificaciones."""
    with tempfile.TemporaryDirectory() as d:
        s, o, b = (os.path.join(d, n) for n in ("x.s", "x.o", "x.bin"))
        open(s, "w").write("".join(f"  {ln}\n" for ln in lines))
        subprocess.run(["clang", "--target=aarch64-linux-gnu", "-march=armv8.2-a+lse+fp16", "-c", s, "-o", o], check=True)
        subprocess.run(["llvm-objcopy", "-O", "binary", "--only-section=.text", o, b], check=True)
        data = open(b, "rb").read()
    assert len(data) == 4 * len(lines)
    return [struct.unpack_from("<I", data, 4 * i)[0] for i in range(len(lines))]


def disasm(words, addr):
    import capstone
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    out = []
    for i, w in enumerate(words):
        ins = list(md.disasm(struct.pack("<I", w), addr + 4 * i))
        out.append(f"{ins[0].mnemonic} {ins[0].op_str}".strip() if ins else f".inst 0x{w:08x}")
    return out


def read_tsv(path):
    return [ln.rstrip("\n").split("\t") for ln in open(path) if ln.strip()]


def load_cases(gen):
    cases = []
    for cid, kind, addr, words, phone, text in read_tsv(os.path.join(gen, "fuzz", "cases.tsv")):
        cases.append(dict(id=int(cid), kind=kind, addr=int(addr, 16), words=[int(w, 16) for w in words.split(",")],
                          phone=phone == "1", text=text))
    return cases


def patch_branch(w, mnem, insns_ahead):
    """Cambia el destino de un salto condicional a +4*insns_ahead (relativo, igual en todas partes)."""
    off = insns_ahead
    if mnem in ("tbz", "tbnz"):
        return (w & ~(0x3FFF << 5)) | ((off & 0x3FFF) << 5)
    return (w & ~(0x7FFFF << 5)) | ((off & 0x7FFFF) << 5)   # b.cond, cbz, cbnz


# ------------------------------------------------------------------ casos
def cmd_cases(so, gen):
    r = random.Random(42)
    rows = []

    def add(kind, addr, words, phone, text):
        rows.append((len(rows), kind, addr, words, phone, text))

    def synth_addr():
        return SEQ_OFF + 16 * len(rows)

    # insn: las del fuzz de M1 en su dirección original (adr/adrp dependen de ella: el celular
    # no las ejecuta en esa dirección, así que allí se omiten).
    for a, w, m, ops in read_tsv(os.path.join(gen, "insn_list.tsv")):
        add("insn", int(a, 16), [int(w, 16)], m not in ("adr", "adrp"), f"{m} {ops}")
    for ln, w in zip(SYNTH_INSN, assemble(SYNTH_INSN)):
        add("insn", synth_addr(), [w], True, ln)
    # mem: todas las formas de memoria del .so (4 ejemplos por forma) + exclusivos sintéticos.
    for a, w, m, ops in read_tsv(os.path.join(gen, "insn_shapes_mem.tsv")):
        add("mem", synth_addr(), [int(w, 16)], True, f"{m} {ops}")
    for seq in SYNTH_MEM:
        add("mem", synth_addr(), assemble(seq), True, " ; ".join(seq))
    # seq: flujo de control con flags.
    plain = read_tsv(os.path.join(gen, "insn_shapes.tsv"))
    setters = [(int(w, 16), f"{m} {o}") for _, w, m, o in plain if m in FLAGSET]
    condops = [(int(w, 16), f"{m} {o}") for _, w, m, o in plain if m in CONDOPS]
    ccmps = [(w, t) for w, t in setters if t.split()[0] in ("ccmp", "ccmn", "fccmp", "fccmpe")]
    marker = assemble([MARKER])[0]
    branches = read_tsv(os.path.join(gen, "insn_shapes_br.tsv"))
    for _, w, m, ops in branches:
        bw = patch_branch(int(w, 16), m, 2)                     # salta el marcador
        for sw, st in r.sample(setters, 4):
            a = synth_addr()
            words = [sw, bw, marker]
            add("seq", a, words, True, " ; ".join(disasm(words, BASE + a)))
        if m.startswith("b."):
            for sw, st in r.sample(ccmps, 2):
                a = synth_addr()
                words = [sw, bw, marker]
                add("seq", a, words, True, " ; ".join(disasm(words, BASE + a)))
    for cw, ct in condops:
        for sw, st in r.sample(setters, 2):
            a = synth_addr()
            add("seq", a, [sw, cw], True, f"{st} ; {ct}")
    os.makedirs(os.path.join(gen, "fuzz"), exist_ok=True)
    with open(os.path.join(gen, "fuzz", "cases.tsv"), "w") as f:
        for cid, kind, addr, words, phone, text in rows:
            f.write(f"{cid}\t{kind}\t{addr:x}\t{','.join(f'{w:08x}' for w in words)}\t{int(phone)}\t{text}\n")
    kinds = {}
    for row in rows:
        kinds[row[1]] = kinds.get(row[1], 0) + 1
    print(f"{len(rows)} casos: " + ", ".join(f"{k} {v}" for k, v in kinds.items()))


# ------------------------------------------------------------------ estados
def rand_x(r, few):
    if few:
        return r.choice(FEW)
    k = r.random()
    if k < 0.3:
        return r.choice(INTS)
    if k < 0.5:
        return r.getrandbits(r.choice([4, 8, 16, 31, 32]))
    if k < 0.6:
        return (-r.getrandbits(16)) & 0xFFFFFFFFFFFFFFFF
    return r.getrandbits(64)


def rand_v(r, few):
    b = bytearray()
    while len(b) < 16:
        k = r.random()
        if few:
            b += struct.pack("<I", r.choice([0, 0x3F800000, 0x7FC00000, 0x80000000, 0xFF800000]))
        elif k < 0.35:
            b += struct.pack("<I", r.choice(F32) if r.random() < 0.6 else struct.unpack("<I", struct.pack("<f", r.uniform(-1e4, 1e4)))[0])
        elif k < 0.6 and len(b) % 8 == 0:
            b += struct.pack("<Q", r.choice(F64) if r.random() < 0.6 else struct.unpack("<Q", struct.pack("<d", r.uniform(-1e6, 1e6)))[0])
        elif k < 0.8:
            b += struct.pack("<I", r.choice([0, 0xFFFFFFFF, 0x7FFF7FFF, 0x80008000, 0x7F7F7F7F, 0x80808080, 0x00010001]))
        else:
            b += struct.pack("<I", r.getrandbits(32))
    return bytes(b[:16])


REG = re.compile(r"^(x|w)(\d+)$")
MEMOP = re.compile(r"\[((?:x\d+|sp)[^\]]*)\](!?)(?:, (\S+))?")   # [base...] (no el [1] de un lane)


def reg_index(t):
    if t == "sp":
        return "sp"
    m = REG.match(t)
    return int(m.group(2)) if m else None


def setup_mem(r, texts, xs, state_no, k_total):
    """Pone base e índices dentro de la ventana (a partir de los operandos de Capstone). Devuelve sp o None."""
    sp = None
    for text in texts:
        mnem = text.split()[0]
        m = MEMOP.search(text)
        if not m:
            continue
        parts = [p.strip() for p in m.group(1).split(",")]
        base = reg_index(parts[0])
        disp, index, ext = 0, None, ""
        for p in parts[1:]:
            if p.startswith("#"):
                disp = int(p[1:], 0)
            elif reg_index(p) is not None:
                index = (reg_index(p), p[0])
            else:
                ext = p.split()[0]
        atomic = ATOMIC.match(mnem) is not None
        if atomic:
            jit = 1 if state_no == k_total - 1 else 0       # el último estado, desalineado: ¿excepción en todos?
        elif base == "sp":
            jit = 16 * r.randint(-16, 16)                   # SP debe seguir alineado a 16 (SCTLR.SA0)
        else:
            jit = (0 if r.random() < 0.5 else r.randint(1, 15)) + 16 * r.randint(-16, 16)
        val = WMID - disp + jit
        if base == "sp":
            # El ARM real comprueba que SP esté alineado a 16 al usarlo como base (SCTLR_EL1.SA0);
            # Unicorn no. Con disp no múltiplo de 16 hay que alinear la base, no el acceso.
            val &= ~0xF
            sp = val
        elif base is not None:
            xs[base] = val
        if index is not None and index[0] != base:
            idx, kind = index
            if kind == "w" or ext in ("sxtw", "uxtw"):
                low = r.randint(-64, 63) if ext == "sxtw" else r.randint(0, 127)
                xs[idx] = (r.getrandbits(32) << 32) | (low & 0xFFFFFFFF)   # los 32 bits altos no deben importar
            else:
                xs[idx] = r.randint(-64, 127) & 0xFFFFFFFFFFFFFFFF
    return sp


def cmd_vectors(so, gen, k_insn, k_mem, k_seq, seed):
    from unicorn import UcError, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
    from unicorn.arm64_const import (UC_ARM64_REG_X0, UC_ARM64_REG_X29, UC_ARM64_REG_X30, UC_ARM64_REG_Q0,
                                     UC_ARM64_REG_SP, UC_ARM64_REG_NZCV, UC_ARM64_REG_FPCR)
    XREGS = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
    QREGS = [UC_ARM64_REG_Q0 + i for i in range(32)]
    r = random.Random(seed)
    cases = load_cases(gen)
    o = Oracle(so)
    uc = o.uc
    uc.mem_map(WIN, WSIZE)
    uc.mem_map(BASE + SEQ_OFF, (16 * len(cases) + 0x1fff) & ~0xfff)
    init = bytes(r.getrandbits(8) for _ in range(WSIZE))
    clrex_at = BASE + SEQ_OFF + 16 * len(cases)
    uc.mem_write(clrex_at, struct.pack("<I", assemble(["clrex"])[0]))
    # Un acceso fuera de la ventana en Unicorn podría caer en memoria propia del oráculo (heap,
    # imagen del .so) que no existe en el host ni en el celular: se trata como excepción.
    outside = []

    def on_mem(uc_, access, addr, size, value, _):
        if not (WIN <= addr and addr + size <= WIN + WSIZE):
            outside.append(addr)
            uc_.emu_stop()
    uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, on_mem)
    out = bytearray()
    n = faults = n_outside = 0
    for cs in cases:
        a = BASE + cs["addr"]
        if cs["addr"] >= SEQ_OFF:
            uc.mem_write(a, b"".join(struct.pack("<I", w) for w in cs["words"]))
        K = {"insn": k_insn, "mem": k_mem, "seq": k_seq}[cs["kind"]]
        texts = cs["text"].split(" ; ")
        for k in range(K):
            few = cs["kind"] == "seq" and r.random() < 0.5
            xs = [rand_x(r, few) for _ in range(31)]
            sp = (r.getrandbits(40) & ~0xF) | 0x10000
            if cs["kind"] == "mem":
                sp = setup_mem(r, texts, xs, k, K) or sp
            nzcv = r.getrandbits(4) << 28
            vs = [rand_v(r, few) for _ in range(32)]
            st_in = STATE.pack(*xs, sp, nzcv, 0) + b"".join(vs)
            is_mem = cs["kind"] == "mem"
            if is_mem:   # solo las de memoria tocan la ventana o el monitor exclusivo
                uc.mem_write(WIN, init)
                uc.emu_start(clrex_at, clrex_at + 4, count=1)     # monitor exclusivo limpio en cada caso
            for reg, v in zip(XREGS, xs):
                uc.reg_write(reg, v)
            uc.reg_write(UC_ARM64_REG_SP, sp)
            uc.reg_write(UC_ARM64_REG_NZCV, nzcv)
            uc.reg_write(UC_ARM64_REG_FPCR, 0)
            for reg, v in zip(QREGS, vs):
                uc.reg_write(reg, int.from_bytes(v, "little"))
            fault = 0
            outside.clear()
            try:
                uc.emu_start(a, a + 4 * len(cs["words"]), count=len(cs["words"]))
            except UcError:
                fault = 1
            if outside:
                fault = 1
                n_outside += 1
            faults += fault
            if fault:
                rec = struct.pack("<II", 1, 0) + st_in + bytes(MAXDIRTY * 20)
            else:
                xo = [uc.reg_read(reg) for reg in XREGS]
                st_out = STATE.pack(*xo, uc.reg_read(UC_ARM64_REG_SP), uc.reg_read(UC_ARM64_REG_NZCV), 0) + \
                    b"".join(uc.reg_read(q).to_bytes(16, "little") for q in QREGS)
                cur = bytes(uc.mem_read(WIN, WSIZE)) if is_mem else init
                dirty = [] if cur == init else [i for i in range(0, WSIZE, 16) if cur[i:i + 16] != init[i:i + 16]]
                chunks = b"".join(struct.pack("<I", i // 16) + cur[i:i + 16] for i in dirty[:MAXDIRTY])
                rec = struct.pack("<II", 0, len(dirty)) + st_out + chunks.ljust(MAXDIRTY * 20, b"\0")
            out += struct.pack("<II", cs["id"], 0) + st_in + rec
            n += 1
    with open(os.path.join(gen, "fuzz", "vectors.bin"), "wb") as f:
        f.write(b"FZ2\0" + struct.pack("<IQII", n, WIN, WSIZE, 0) + init + out)
    print(f"{len(cases)} casos, {n} vectores ({faults} con excepción en Unicorn, de ellos {n_outside} por acceso fuera de la ventana)")


# ------------------------------------------------------------------ stubs del celular
def cmd_asm(gen):
    """Un stub por caso: mrs x30, tpidr_el0 (x30 de prueba, ver phone_run.S); el código; b pb_save_state."""
    cases = load_cases(gen)
    s = ["// Generado por tools/py/fuzz.py asm a partir de libpayback3.so. NO va a git.", "  .text", "  .p2align 2"]
    for cs in cases:
        if not cs["phone"]:
            continue
        s.append(f"pb_stub_{cs['id']}:   // {cs['text']}")
        s.append("  mrs x30, tpidr_el0")
        s += [f"  .inst 0x{w:08x}" for w in cs["words"]]
        s.append("  b pb_save_state")
    s += ["  .section .data.rel.ro,\"aw\"", "  .p2align 3", "  .globl pb_stub_table", "pb_stub_table:"]
    s += [f"  .quad {'pb_stub_' + str(cs['id']) if cs['phone'] else '0'}" for cs in cases]
    s += ["  .globl pb_stub_count", "pb_stub_count:", f"  .quad {len(cases)}", ""]
    open(os.path.join(gen, "fuzz", "stubs.S"), "w").write("\n".join(s))
    print(f"stubs.S: {sum(c['phone'] for c in cases)} stubs de {len(cases)} casos")


# ------------------------------------------------------------------ comparación
def parse_rec(b, off):
    fault, nd = struct.unpack_from("<II", b, off)
    st = b[off + 8: off + 8 + STATE_SIZE]
    ch = b[off + 8 + STATE_SIZE: off + REC_SIZE]
    return fault, nd, st, ch


def rec_diff(ra, rb):
    """'' si son iguales; si no, la primera diferencia legible."""
    fa, na, sa, ca = ra
    fb, nb, sb, cb = rb
    if fa == 2 or fb == 2:
        return None                    # no comparable (no se ejecutó en esa banda)
    if fa != fb:
        return f"excepción: {fa} vs {fb}"
    if fa == 1:
        return ""
    xa, xb = STATE.unpack_from(sa), STATE.unpack_from(sb)
    for i in range(31):
        if xa[i] != xb[i]:
            return f"x{i}: {xa[i]:016x} vs {xb[i]:016x}"
    if xa[31] != xb[31]:
        return f"sp: {xa[31]:x} vs {xb[31]:x}"
    if xa[32] >> 28 != xb[32] >> 28:
        return f"nzcv: {xa[32] >> 28:x} vs {xb[32] >> 28:x}"
    for i in range(32):
        va, vb = sa[STATE.size + 16 * i: STATE.size + 16 * i + 16], sb[STATE.size + 16 * i: STATE.size + 16 * i + 16]
        if va != vb:
            return f"v{i}: {va[::-1].hex()} vs {vb[::-1].hex()}"
    if na != nb or ca[:20 * min(na, MAXDIRTY)] != cb[:20 * min(nb, MAXDIRTY)]:
        return f"ventana: {na} bloques modificados vs {nb} (o contenido distinto)"
    return ""


def cmd_compare(gen, vectors, others):
    cases = {c["id"]: c for c in load_cases(gen)}
    vb = open(vectors, "rb").read()
    assert vb[:4] == b"FZ2\0"
    n, _, wsize, _ = struct.unpack_from("<IQII", vb, 4)
    p0 = 4 + 20 + wsize
    bands = []
    for path in others:
        b = open(path, "rb").read()
        assert b[:4] == b"FZR\0" and struct.unpack_from("<I", b, 4)[0] == n, path
        bands.append((os.path.basename(path), b))
    stats, fails = {}, {}
    for i in range(n):
        off = p0 + i * (8 + STATE_SIZE + REC_SIZE)
        cid, = struct.unpack_from("<I", vb, off)
        uni = parse_rec(vb, off + 8 + STATE_SIZE)
        kind = cases[cid]["kind"]
        recs = [("unicorn", uni)] + [(name, parse_rec(b, 8 + i * REC_SIZE)) for name, b in bands]
        for x in range(len(recs)):
            for y in range(x + 1, len(recs)):
                d = rec_diff(recs[x][1], recs[y][1])
                key = (kind, recs[x][0], recs[y][0])
                st = stats.setdefault(key, [0, 0, 0])
                if d is None:
                    st[2] += 1
                elif d == "":
                    st[0] += 1
                else:
                    st[1] += 1
                    fails.setdefault(key, {}).setdefault(cid, (cases[cid]["text"], d, 0))
                    t, dd, c = fails[key][cid]
                    fails[key][cid] = (t, dd, c + 1)
    print("| tipo | banda A | banda B | casos iguales | distintos | no comparables |")
    print("|---|---|---|---|---|---|")
    for (kind, a, b), (ok, bad, na) in sorted(stats.items()):
        print(f"| {kind} | {a} | {b} | {ok} | {bad} | {na} |")
    for key, fl in sorted(fails.items()):
        print(f"\n### {key[0]}: {key[1]} ≠ {key[2]} ({len(fl)} códigos)")
        # Resumen: mnemónico (con "[sp" si la base es sp) x tipo de la primera diferencia.
        summ = {}
        for cid, (t, d, c) in fl.items():
            k = (t.split()[0] + (" [sp]" if "[sp" in t else ""), d.split(":")[0])
            summ[k] = summ.get(k, 0) + c
        print("resumen: " + ", ".join(f"{m} ({d}) {c}" for (m, d), c in sorted(summ.items(), key=lambda kv: -kv[1])))
        for cid, (t, d, c) in sorted(fl.items())[:60]:
            print(f"- caso {cid} `{t}`: {c} estado(s); primera diferencia {d}")
    return 1 if fails else 0


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "cases":
        cmd_cases(*sys.argv[2:4])
    elif cmd == "vectors":
        so, gen, ki, km, ks = sys.argv[2:7]
        cmd_vectors(so, gen, int(ki), int(km), int(ks), int(sys.argv[7]) if len(sys.argv) > 7 else 1234)
    elif cmd == "asm":
        cmd_asm(sys.argv[2])
    elif cmd == "compare":
        sys.exit(cmd_compare(sys.argv[2], sys.argv[3], sys.argv[4:]))
    else:
        sys.exit(f"subcomando desconocido: {cmd}")
