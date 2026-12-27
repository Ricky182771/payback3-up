#!/usr/bin/env python3
"""reconcile.py — une las fuentes de puntos de entrada de funciones y reporta discrepancias.

Fuentes:
  ghidra  : generated/functions.json (ExportFunctions.java)
  fde     : FDEs de .eh_frame (vía `llvm-dwarfdump --eh-frame`)
  export  : símbolos FUNC/NOTYPE definidos en .dynsym dentro de .text
  reloc   : destinos de relocaciones (RELR/RELATIVE o ABS64) que caen en .text
            (vtables, tablas de callbacks, .init_array...)
  outline : fragmentos separados con salto directo de ida y vuelta

Salida: generated/entries.json con una entrada por dirección:
  {"addr", "end", "end_source", "name", "sources": [...], "category"}
y un resumen por categorías en stdout.

Para símbolos NOTYPE de tamaño 0 (asm a mano sin FDE) la extensión se calcula
siguiendo el flujo de control con Capstone (ver flow_extent()).

Uso: python3 -I tools/py/reconcile.py <libpayback3.so> <functions.json> <relocs.tsv> <out.json>
"""
import bisect
import json
import os
import re
import subprocess
import sys
from collections import Counter

import capstone
from capstone import arm64_const as A

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import a64


def read_elf_sections(so):
    """Devuelve {nombre: (addr, offset, size)} usando llvm-readelf."""
    out = subprocess.run(["llvm-readelf", "-SW", so], capture_output=True, text=True, check=True).stdout
    secs = {}
    for line in out.splitlines():
        m = re.match(r"\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)", line)
        if m:
            secs[m.group(1)] = (int(m.group(2), 16), int(m.group(3), 16), int(m.group(4), 16))
    return secs


def read_dynsym(so):
    out = subprocess.run(["llvm-readelf", "--dyn-syms", "-W", so], capture_output=True, text=True, check=True).stdout
    syms = []
    for line in out.splitlines():
        p = line.split()
        if len(p) >= 8 and p[0][:-1].isdigit() and p[6] != "UND":
            syms.append({"value": int(p[1], 16), "size": int(p[2]), "type": p[3], "name": p[7].split("@")[0]})
    return syms


def read_fdes(so):
    try:
        out = subprocess.run(["llvm-dwarfdump", "--eh-frame", so], capture_output=True, text=True, check=True).stdout
    except FileNotFoundError:
        # llvm-mingw no trae llvm-dwarfdump; llvm-objdump --dwarf=frames da las mismas lineas FDE.
        out = subprocess.run(["llvm-objdump", "--dwarf=frames", so], capture_output=True, text=True, check=True).stdout
    return [(int(a, 16), int(b, 16)) for a, b in re.findall(r" FDE cie=\S+ pc=([0-9a-f]+)\.\.\.([0-9a-f]+)", out)]


def flow_extent(code, text_addr, entry, known_entries, limit=0x20000):
    """Extensión de una función sin FDE ni tamaño (asm a mano) siguiendo el flujo.

    Recorre todos los caminos desde `entry`: sigue b/b.cond/cbz/tbz dentro de la función,
    para en ret / br / b a otra función conocida. Devuelve (fin_exclusivo, nº instrucciones).
    """
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True
    seen, work, end = set(), [entry], entry
    while work:
        pc = work.pop()
        while entry <= pc < entry + limit and pc not in seen:
            if pc != entry and pc in known_entries:
                break                       # caímos en otra función: frontera
            seen.add(pc)
            off = pc - text_addr
            ins = next(md.disasm(code[off:off + 4], pc), None)
            if ins is None:
                break                       # datos o instrucción inválida
            end = max(end, pc + 4)
            grp = set(ins.groups)
            if A.ARM64_GRP_RET in grp or ins.mnemonic in ("ret", "br", "braa", "brab"):
                break
            if A.ARM64_GRP_JUMP in grp:
                op = ins.operands[-1]
                if op.type == A.ARM64_OP_IMM:
                    tgt = op.imm
                    if tgt in known_entries and tgt != entry:
                        if ins.mnemonic == "b":
                            break           # llamada de cola a otra función
                    else:
                        work.append(tgt)
                if ins.mnemonic == "b":     # incondicional: no hay "caída" a la siguiente
                    break
            pc += 4
    return end, len(seen)


def outlines(code, text_addr, entries, fdes):
    """Recupera fragmentos cortos sin FDE: b al hueco y b de vuelta al siguiente PC."""
    top = text_addr + len(code)
    ranges = sorted((e["addr"], min(e["end"], top)) for e in entries
                    if e["end"] and text_addr <= e["addr"] < top)
    fdes = sorted(fdes)
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True

    def jump(pc):
        off = pc - text_addr
        w = int.from_bytes(code[off:off + 4], "little")
        return a64.branch_target(w, pc) if w >> 26 == 5 else None

    end = text_addr
    for lo, hi in ranges:
        if 8 <= lo - end <= 32 and end % 4 == 0 and lo % 4 == 0:
            back = jump(lo - 4)
            if back is not None:
                i = bisect.bisect_right(fdes, (back - 4, top)) - 1
                if i >= 0 and fdes[i][0] <= back - 4 < back < fdes[i][1] and jump(back - 4) == end:
                    body = list(md.disasm(code[end - text_addr:lo - text_addr - 4], end))
                    if 4 * len(body) == lo - end - 4 and all(
                            not set(ins.groups) & {A.ARM64_GRP_JUMP, A.ARM64_GRP_CALL, A.ARM64_GRP_RET}
                            for ins in body):
                        yield end, lo
        end = max(end, hi)


def switch_targets(code, text_addr, data, br):
    """Destinos de un `br` de switch con tabla de desplazamientos (la forma que genera clang):
    cmp wI, #N / b.hi|b.ls ... adrp+add xT / adr xB / ldrb|ldrh wO, [xT, xI{, lsl #1}] / add xB, xB, xO, lsl #2 / br xB.
    None si no es esa forma; [] si lo es pero no se pudo acotar el índice. Los registros se siguen hacia atrás, sin contar con el orden."""
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    start = max(text_addr, br - 4 * 24)
    ins = list(md.disasm(code[start - text_addr:br - text_addr], start))
    # Más atrás de un salto incondicional el flujo no es lineal: los registros pueden venir de otro sitio.
    ins = ins[max([n + 1 for n, x in enumerate(ins) if x.mnemonic in ("b", "ret", "br")], default=0):]
    target = next(md.disasm(code[br - text_addr:br - text_addr + 4], br)).op_str

    def back(i, rx):
        while i > 0:
            i -= 1
            m = re.fullmatch(rx, f"{ins[i].mnemonic} {ins[i].op_str}")
            if m:
                return i, m
        return -1, None
    i, add = back(len(ins), rf"add {target}, (x\d+), [xw](\d+)(?:, uxtw|, lsl)? #2")
    if add is None or any(re.match(rf"{target}\b", x.op_str) and not x.mnemonic.startswith(("cmp", "st", "cb", "tb")) for x in ins[i + 1:]):
        return None   # clang puede intercalar instrucciones entre el add y el br, pero ninguna debe tocar el destino
    _, base = back(i, rf"adr {add[1]}, #(0x[0-9a-f]+)")
    j, ld = back(i, rf"ldr([bh]) w{add[2]}, \[(x\d+), [xw](\d+)(?:, uxtw)?(?:,? ?lsl #1| #1)?\]")
    if base is None or ld is None:
        return None
    k, lo = back(j, rf"add {ld[2]}, (x\d+), #(0x[0-9a-f]+|\d+)")
    _, page = back(k, rf"adrp {lo[1]}, #(0x[0-9a-f]+)") if lo else (-1, None)
    c, cmp = back(j, rf"cmp w{ld[3]}, #(0x[0-9a-f]+|\d+)")
    if page is None or cmp is None or ins[c + 1].mnemonic not in ("b.hi", "b.ls"):
        return []
    if any(re.match(rf"[wx]{ld[3]}\b", x.op_str) and not x.mnemonic.startswith(("cmp", "st", "cb", "tb")) for x in ins[c + 1:j]):
        return []   # el índice cambia después del cmp: ese no es su límite
    table, size = int(page[1], 16) + int(lo[2], 0), 2 if ld[1] == "h" else 1
    raw = data(table, (int(cmp[1], 0) + 1) * size)
    return sorted({int(base[1], 16) + 4 * int.from_bytes(raw[n:n + size], "little") for n in range(0, len(raw), size)})


def main():
    so, fjson, relocs_tsv, out_json = sys.argv[1:5]
    secs = read_elf_sections(so)
    text_addr, text_off, text_size = secs[".text"]
    plt_addr, _, plt_size = secs[".plt"]
    in_text = lambda a: text_addr <= a < text_addr + text_size
    in_plt = lambda a: plt_addr <= a < plt_addr + plt_size
    code = open(so, "rb").read()[text_off:text_off + text_size]

    entries = {}   # addr -> dict

    def add(addr, src, name=None, end=None, end_src=None):
        e = entries.setdefault(addr, {"addr": addr, "sources": set(), "name": None, "end": None, "end_source": None})
        e["sources"].add(src)
        if name and (e["name"] is None or src == "export"):
            e["name"] = name
        if end and e["end"] is None:
            e["end"], e["end_source"] = end, end_src

    ghidra = json.load(open(fjson))["functions"]
    ghidra_body = []   # (inicio, fin, entry) de cada rango, para saber si una dirección cae DENTRO de una función
    for f in ghidra:
        a = int(f["entry"], 16)
        rng = [(int(s, 16), int(e, 16)) for s, e in f["ranges"]]
        first = next((r for r in rng if r[0] == a), rng[0])
        add(a, "ghidra", f["export_name"] or f["name"], first[1], "ghidra")
        for s, e in rng:
            ghidra_body.append((s, e, a))
    ghidra_body.sort()

    fdes = read_fdes(so)
    for s, e in fdes:
        add(s, "fde", end=e, end_src="fde")
        entries[s]["end"], entries[s]["end_source"] = e, "fde"   # el FDE manda sobre Ghidra

    asm_syms = []
    for s in read_dynsym(so):
        if s["type"] in ("FUNC", "NOTYPE") and (in_text(s["value"]) or in_plt(s["value"])):
            add(s["value"], "export", s["name"], s["value"] + s["size"] if s["size"] else None, "dynsym")
            if s["size"] == 0 and s["type"] == "NOTYPE":
                asm_syms.append(s)

    # Punteros a código dentro de datos: RELATIVE (RELR) con destino en .text, y ABS64 contra
    # un símbolo definido en .text (vtables de C++ apuntando a métodos exportados).
    symval = {s["name"]: s["value"] for s in read_dynsym(so)}
    for line in open(relocs_tsv).read().splitlines()[1:]:
        table, off, typ, sym, addend, target = line.split("\t")
        if typ == "R_AARCH64_RELATIVE":
            a = int(addend, 16)
        elif typ == "R_AARCH64_ABS64" and sym.split("@")[0] in symval:
            a = symval[sym.split("@")[0]] + int(addend, 16)
        else:
            continue
        if in_text(a):
            add(a, "reloc")

    known = set(entries)

    # Extensión de los símbolos asm sin tamaño ni FDE.
    asm_report = []
    for s in asm_syms:
        e = entries[s["value"]]
        if "fde" in e["sources"]:
            continue
        end, n = flow_extent(code, text_addr, s["value"], known)
        e["end"], e["end_source"] = end, "flow"
        e["asm"] = True
        g = next((x for x in ghidra if int(x["entry"], 16) == s["value"]), None)
        asm_report.append({"name": s["name"], "addr": hex(s["value"]), "flow_end": hex(end), "flow_insns": n,
                           "ghidra_ranges": g["ranges"] if g else None})

    for lo, hi in outlines(code, text_addr, entries.values(), fdes):
        add(lo, "outline", end=hi, end_src="ida_y_vuelta")

    # Clasificación de cada entrada.
    starts = [b[0] for b in ghidra_body]

    def inside_ghidra(a):
        i = bisect.bisect_right(starts, a) - 1
        while i >= 0 and ghidra_body[i][0] <= a:
            s, e, ent = ghidra_body[i]
            if s <= a < e and ent != a:
                return ent
            i -= 1
            if i >= 0 and a - ghidra_body[i][0] > 0x100000:
                break
        return None

    fde_starts = sorted(fdes)

    def inside_fde(a):
        i = bisect.bisect_right(fde_starts, (a, 1 << 64)) - 1
        if i >= 0 and fde_starts[i][0] < a < fde_starts[i][1]:
            return fde_starts[i][0]
        return None

    cats = Counter()
    for a, e in entries.items():
        src = e["sources"]
        if e.get("asm"):
            cat = "asm_sin_fde"
        elif "outline" in src:
            cat = "outline_sin_fde"
        elif {"ghidra", "fde"} <= src:
            cat = "ghidra+fde"
        elif "ghidra" in src and in_plt(a):
            cat = "solo_ghidra:plt"
        elif "ghidra" in src and "fde" not in src:
            host = inside_fde(a)
            if host is not None:   # Ghidra partió en dos una función que el FDE describe entera
                cat = "solo_ghidra:dentro_de_otra_fde"
                e["inside_fde"] = hex(host)
            else:
                cat = "solo_ghidra:sin_fde"
        elif "fde" in src:
            host = inside_ghidra(a)
            cat = "fde_dentro_de_funcion_ghidra" if host is not None else "fde_sin_ghidra"
            if host is not None:
                e["inside_ghidra_function"] = hex(host)
        elif "export" in src:
            cat = "export_sin_ghidra_ni_fde"
        else:  # solo reloc
            host = inside_ghidra(a)
            cat = "reloc_dentro_de_funcion" if host is not None else "reloc_sin_funcion"
            if host is not None:
                e["inside_ghidra_function"] = hex(host)
        e["category"] = cat
        cats[cat] += 1
        if "reloc" in src and cat not in ("reloc_dentro_de_funcion", "reloc_sin_funcion"):
            cats["  (de ellas con puntero por reloc)"] += 1

    # FDEs cuyo fin no coincide con el fin del primer rango de Ghidra (funciones partidas o fusionadas).
    gend = {int(f["entry"], 16): int(f["ranges"][0][1], 16) for f in ghidra}
    size_mismatch = sum(1 for s, e in fdes if s in gend and gend[s] != e)

    # Tablas de switch que Ghidra no resolvió (el juego saltaba a media función). Las que sí resolvió
    # sirven de comprobación: los dos métodos tienen que dar los mismos destinos.
    elf = open(so, "rb").read()
    ro = [x for n, x in secs.items() if n.startswith(".rodata")]

    def data(addr, n):
        a, off, _ = next(x for x in ro if x[0] <= addr and addr + n <= x[0] + x[2])
        return elf[off + addr - a:off + addr - a + n]
    known_sw = {int(s["br"], 16): sorted({int(t, 16) for t in s["targets"]}) for f in ghidra for s in f.get("switches") or []}
    extra, same = [], 0
    for off in range(0, len(code) - 3, 4):
        if int.from_bytes(code[off:off + 4], "little") & 0xFFFFFC1F != 0xD61F0000:
            continue
        br = text_addr + off
        tg = switch_targets(code, text_addr, data, br)
        if not tg:
            if tg is not None and br not in known_sw:
                print(f"AVISO: switch {br:#x} sin resolver (ni Ghidra ni la tabla): el juego se pararía al llegar")
            continue
        if br in known_sw:
            assert tg == known_sw[br], f"switch {br:#x}: {[hex(t) for t in tg]} != Ghidra {[hex(t) for t in known_sw[br]]}"
            same += 1
        else:
            extra.append({"br": hex(br), "targets": [hex(t) for t in tg]})
    print(f"switches: {len(known_sw)} de Ghidra ({same} comprobados con la tabla), {len(extra)} añadidos: {[e['br'] for e in extra]}")

    out = sorted(entries.values(), key=lambda e: e["addr"])
    for e in out:
        e["sources"] = sorted(e["sources"])
        e["addr"] = hex(e["addr"])
        e["end"] = hex(e["end"]) if e["end"] else None
    json.dump({"text": [hex(text_addr), hex(text_addr + text_size)], "plt": [hex(plt_addr), hex(plt_addr + plt_size)],
               "entries": out, "asm": asm_report, "switches": extra}, open(out_json, "w"), indent=1)

    print(f"FDEs: {len(fdes)}  funciones Ghidra: {len(ghidra)}  entradas unidas: {len(out)}")
    print(f"FDE con fin distinto al primer rango de Ghidra: {size_mismatch}")
    for k, v in sorted(cats.items(), key=lambda kv: -kv[1]):
        print(f"{v:7d}  {k}")
    for r in asm_report:
        print("asm:", r)


if __name__ == "__main__":
    main()
