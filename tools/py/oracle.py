#!/usr/bin/env python3
"""Oráculo: ejecuta el código ARM64 ORIGINAL de libpayback3.so en Unicorn.

Carga el .so como lo haría el linker de Android (PT_LOAD + RELR + RELA + JMPREL), y los
imports apuntan a "handles" en una zona propia: cuando el PC llega a un handle, un hook en
Python hace de libc (malloc, memcpy, cos, ...) y vuelve a LR.

Uso como módulo:
    o = Oracle(so_path)
    ret = o.call(lzma_alone, [src, n, dst, m])      # direcciones relativas al .so
    buf = o.alloc(1000); o.write(buf, b"..."); o.read(buf, 10)
"""
import math
import struct
import sys

from unicorn import Uc, UcError, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_BLOCK, UC_HOOK_CODE, UC_PROT_ALL
from unicorn.arm64_const import *

BASE = 0x40000000          # base de carga (la misma que usa el runtime en modo comparación)
HANDLES = 0x0E000000       # imports: 16 bytes por handle
EXIT = HANDLES + 0xFFF0    # dirección de retorno de call(): para la emulación
RET = HANDLES + 0xFFE0     # retorno de una llamada al invitado hecha desde un import (pthread_once...)
DATAIMP = 0x0C000000       # objetos de datos importados (stdout, __stack_chk_guard...): fuera del heap
STACK = 0x0F000000
STACK_SIZE = 8 << 20
TLS = 0x0D000000
HEAP = 0x10000000
HEAP_SIZE = 512 << 20
STACK_GUARD = 0x5A5AA5A5C3C33C3C   # mismo valor que runtime/shims.cpp
# getauxval: lo que da el Galaxy A15 (A55/A76), medido de nuevo en M3. AT_HWCAP = fp asimd evtstrm aes pmull sha1 sha2 crc32
# atomics fphp asimdhp cpuid asimdrdm lrcpc dcpop asimddp (bits 0,1,3-12,15,16,20); AT_HWCAP2 = 0.
AUXV = {16: 0x119FFF, 26: 0}   # mismo valor que runtime/shims.cpp
GETTID = 1000                  # tid fijo (el runtime lo usa igual en modo oráculo)

R_RELATIVE, R_ABS64, R_GLOB_DAT, R_JUMP_SLOT = 1027, 257, 1025, 1026
DT_RELA, DT_RELASZ, DT_JMPREL, DT_PLTRELSZ = 7, 8, 23, 2
DT_ANDROID_RELR, DT_ANDROID_RELRSZ = 0x6FFFE000, 0x6FFFE001


class Elf:
    """Lector mínimo de ELF64: PT_LOAD, dinámica, .dynsym y relocaciones."""

    def __init__(self, path):
        self.data = d = open(path, "rb").read()
        phoff, = struct.unpack_from("<Q", d, 0x20)
        phentsize, phnum = struct.unpack_from("<HH", d, 0x36)
        self.loads, self.dyn = [], {}
        for i in range(phnum):
            p_type, _, off, vaddr, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", d, phoff + i * phentsize)
            if p_type == 1:
                self.loads.append((off, vaddr, filesz, memsz))
            elif p_type == 2:
                for o in range(off, off + filesz, 16):
                    tag, val = struct.unpack_from("<qQ", d, o)
                    if tag == 0:
                        break
                    self.dyn.setdefault(tag, val)
        # .dynsym / .dynstr por la tabla de secciones
        shoff, = struct.unpack_from("<Q", d, 0x28)
        shentsize, shnum, _ = struct.unpack_from("<HHH", d, 0x3A)
        secs = [struct.unpack_from("<IIQQQQIIQQ", d, shoff + i * shentsize) for i in range(shnum)]
        dynsym = next(s for s in secs if s[1] == 11)
        dynstr = secs[dynsym[6]]
        self.syms = []
        for o in range(dynsym[4], dynsym[4] + dynsym[5], 24):
            name, info, _, shndx, value, size = struct.unpack_from("<IBBHQQ", d, o)
            s = dynstr[4] + name
            nm = d[s:d.index(b"\0", s)].decode()
            self.syms.append((nm, value, shndx, info & 15))

    def off(self, va):
        for off, vaddr, filesz, _ in self.loads:
            if vaddr <= va < vaddr + filesz:
                return va - vaddr + off
        raise ValueError(hex(va))

    def relocs(self):
        """(offset, type, sym, addend) de RELA, JMPREL y RELR."""
        d = self.data
        for tag, sz in ((DT_RELA, DT_RELASZ), (DT_JMPREL, DT_PLTRELSZ)):
            if tag in self.dyn:
                o = self.off(self.dyn[tag])
                for i in range(self.dyn[sz] // 24):
                    r_off, info, add = struct.unpack_from("<QQq", d, o + 24 * i)
                    yield r_off, info & 0xFFFFFFFF, info >> 32, add
        if DT_ANDROID_RELR in self.dyn:
            o = self.off(self.dyn[DT_ANDROID_RELR])
            where = 0
            for i in range(self.dyn[DT_ANDROID_RELRSZ] // 8):
                e, = struct.unpack_from("<Q", d, o + 8 * i)
                if e & 1 == 0:
                    where = e
                    yield where, R_RELATIVE, 0, struct.unpack_from("<Q", d, self.off(where))[0]
                    where += 8
                else:
                    for b in range(63):
                        if (e >> (b + 1)) & 1:
                            w = where + 8 * b
                            yield w, R_RELATIVE, 0, struct.unpack_from("<Q", d, self.off(w))[0]
                    where += 63 * 8


class GuestError(Exception):
    pass


class Oracle:
    def __init__(self, so_path, trace=None, coverage=None):
        self.elf = Elf(so_path)
        self.uc = uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        # CPU "max": el modelo por defecto de Unicorn (Cortex-A72, v8.0) no tiene LSE y daría
        # instrucción indefinida en ldadd/swp/cas, que el .so sí usa (libc++abi, GameActivity).
        uc.ctl_set_cpu_model(UC_CPU_ARM64_MAX)
        span = max(v + m for _, v, _, m in self.elf.loads)
        span = (span + 0xFFFF) & ~0xFFFF
        uc.mem_map(BASE, span, UC_PROT_ALL)
        for off, vaddr, filesz, _ in self.elf.loads:
            uc.mem_write(BASE + vaddr, self.elf.data[off:off + filesz])
        for addr, size in ((HANDLES, 0x10000), (STACK, STACK_SIZE), (TLS, 0x1000), (HEAP, HEAP_SIZE), (DATAIMP, 0x10000)):
            uc.mem_map(addr, size, UC_PROT_ALL)
        uc.mem_write(HANDLES, b"\xc0\x03\x5f\xd6" * (0x10000 // 4))   # "ret" por si acaso
        self.data_objs = {}
        self.dataimp_top = DATAIMP
        self.heap_top = HEAP
        self.sizes = {}         # bloque del heap -> tamaño (para realloc)
        self.atexit = []        # (fn, arg, dso) de __cxa_atexit, en orden
        self.keys = []          # destructores de pthread_key_create
        self.specific = {}      # pthread_setspecific (un solo hilo)
        self.ret_stack = []     # llamadas anidadas al invitado: (x30 a restaurar, función que da x0)
        self.calls = []         # registro de imports llamados: (nombre, desde, argumentos)
        self.handle_names = []
        self.handles = {}
        self._apply_relocs()
        uc.mem_write(TLS + 0x28, struct.pack("<Q", STACK_GUARD))
        uc.reg_write(UC_ARM64_REG_TPIDR_EL0, TLS)
        uc.reg_write(UC_ARM64_REG_CPACR_EL1, 0x300000)   # habilita FP/SIMD
        uc.hook_add(UC_HOOK_CODE, self._on_import, begin=HANDLES, end=HANDLES + 0xFFFF)
        if trace:
            uc.hook_add(UC_HOOK_CODE, trace, begin=BASE, end=BASE + span)
        if coverage is not None:   # set() que recibe las direcciones (relativas) de cada instrucción ejecutada
            def on_block(uc_, addr, size, _):
                coverage.update(range(addr - BASE, addr - BASE + size, 4))
            uc.hook_add(UC_HOOK_BLOCK, on_block, begin=BASE, end=BASE + span)
        self.out = []   # lo que el invitado imprime (fprintf...)

    # ------------------------------------------------------------ carga
    def _handle(self, name):
        if name not in self.handles:
            self.handles[name] = HANDLES + 16 * len(self.handle_names)
            self.handle_names.append(name)
        return self.handles[name]

    def _data_import(self, name):
        if name not in self.data_objs:
            a = self.dataimp_top
            self.dataimp_top += 512
            if name == "__stack_chk_guard":
                self.write(a, struct.pack("<Q", STACK_GUARD))
            elif name in ("stdout", "stderr", "stdin"):
                self.write(a, struct.pack("<Q", a + 64))
            self.data_objs[name] = a
        return self.data_objs[name]

    def _apply_relocs(self):
        for off, typ, sym, add in self.elf.relocs():
            if typ == R_RELATIVE:
                v = BASE + add
            elif typ in (R_ABS64, R_GLOB_DAT, R_JUMP_SLOT):
                name, value, shndx, stype = self.elf.syms[sym]
                if shndx != 0:
                    v = BASE + value
                elif stype == 1:   # STT_OBJECT
                    v = self._data_import(name)
                else:
                    v = self._handle(name)
                if typ != R_JUMP_SLOT:
                    v += add
            else:
                raise GuestError(f"relocación {typ}")
            self.uc.mem_write(BASE + off, struct.pack("<Q", v & 0xFFFFFFFFFFFFFFFF))

    # ------------------------------------------------------------ memoria
    def alloc(self, n, align=16):
        a = (self.heap_top + align - 1) & ~(align - 1)
        self.heap_top = a + max(n, 1)
        if self.heap_top > HEAP + HEAP_SIZE:
            raise GuestError("heap del oráculo agotado")
        self.sizes[a] = n
        return a

    def read(self, a, n):
        return bytes(self.uc.mem_read(a, n))

    def write(self, a, b):
        self.uc.mem_write(a, bytes(b))

    def cstr(self, a):
        out = bytearray()
        while True:
            chunk = self.read(a + len(out), 64)
            i = chunk.find(b"\0")
            if i >= 0:
                return bytes(out + chunk[:i]).decode("latin-1")
            out += chunk

    # ------------------------------------------------------------ imports (libc en Python)
    def x(self, i):
        return self.uc.reg_read(UC_ARM64_REG_X0 + i) if i < 29 else self.uc.reg_read([UC_ARM64_REG_X29, UC_ARM64_REG_X30][i - 29])

    def d(self, i):
        return struct.unpack("<d", struct.pack("<Q", self.uc.reg_read(UC_ARM64_REG_D0 + i)))[0]

    def guest_call_from_import(self, fn, args, result=lambda: 0):
        """Desde un import, llama a código invitado (pthread_once, ...). Al volver (dirección RET),
        el import "termina": x0 = result() y se vuelve a quien llamó al import."""
        self.ret_stack.append((self.x(30), result))
        for i, a in enumerate(args):
            self.uc.reg_write(UC_ARM64_REG_X0 + i, a & 0xFFFFFFFFFFFFFFFF)
        self.uc.reg_write(UC_ARM64_REG_X30, RET)
        self.uc.reg_write(UC_ARM64_REG_PC, fn)

    def _on_import(self, uc, addr, size, _):
        if addr == EXIT:
            uc.emu_stop()
            return
        if addr == RET:
            lr, result = self.ret_stack.pop()
            uc.reg_write(UC_ARM64_REG_X0, result())
            uc.reg_write(UC_ARM64_REG_PC, lr)
            return
        name = self.handle_names[(addr - HANDLES) // 16]
        x = self.x
        self.calls.append((name, x(30) - BASE, [x(i) for i in range(4)]))
        r = None
        if name == "malloc":
            r = self.alloc(x(0))
        elif name == "calloc":
            r = self.alloc(x(0) * x(1))   # el heap del oráculo empieza a cero y no se reutiliza
        elif name == "free":
            pass
        elif name == "realloc":
            r = self.alloc(x(1))
            if x(0):
                self.write(r, self.read(x(0), min(x(1), self.sizes[x(0)])))
        elif name == "memalign":
            r = self.alloc(x(1), max(x(0), 16))
        elif name == "posix_memalign":
            self.write(x(0), struct.pack("<Q", self.alloc(x(2), max(x(1), 16))))
            r = 0
        elif name == "strlen":
            r = len(self.cstr(x(0)).encode("latin-1"))
        elif name == "strcpy":
            self.write(x(0), self.cstr(x(1)).encode("latin-1") + b"\0")
            r = x(0)
        elif name == "getauxval":
            r = AUXV.get(x(0), 0)
        elif name == "__system_property_get":
            self.write(x(1), b"\0")   # ninguna propiedad definida (igual en el runtime)
            r = 0
        elif name == "syscall":
            if x(0) != 178:   # __NR_gettid en arm64
                raise GuestError(f"syscall {x(0)} sin implementar")
            r = GETTID
        elif name in ("pthread_mutex_lock", "pthread_mutex_unlock", "pthread_mutex_init", "pthread_mutex_destroy",
                      "pthread_mutex_trylock"):
            r = 0   # un solo hilo; la memoria del mutex del invitado no se toca (igual que el runtime)
        elif name == "__cxa_atexit":
            self.atexit.append((x(0), x(1), x(2)))
            r = 0
        elif name == "pthread_key_create":
            self.write(x(0), struct.pack("<i", len(self.keys)))
            self.keys.append(x(1))
            r = 0
        elif name == "pthread_getspecific":
            r = self.specific.get(x(0) & 0xFFFFFFFF, 0)
        elif name == "pthread_setspecific":
            self.specific[x(0) & 0xFFFFFFFF] = x(1)
            r = 0
        elif name == "pthread_once":
            st, = struct.unpack("<i", self.read(x(0), 4))
            if st == 2:
                r = 0
            else:
                self.write(x(0), struct.pack("<i", 2))   # bionic: 0 sin empezar, 2 hecho
                self.guest_call_from_import(x(1), [])
                return
        elif name in ("memcpy", "memmove"):
            self.write(x(0), self.read(x(1), x(2)))
            r = x(0)
        elif name == "memset":
            self.write(x(0), bytes([x(1) & 0xFF]) * x(2))
            r = x(0)
        elif name == "cos":
            uc.reg_write(UC_ARM64_REG_Q0, struct.unpack("<Q", struct.pack("<d", math.cos(self.d(0))))[0])
        elif name == "fprintf":
            self.out.append(self.cstr(x(1)))
            r = 0
        elif name in ("abort", "__stack_chk_fail"):
            raise GuestError(f"{name} llamado desde 0x{x(30) - BASE:x}")
        else:
            raise GuestError(f"import sin implementar en el oráculo: {name}")
        if r is not None:
            uc.reg_write(UC_ARM64_REG_X0, r)
        uc.reg_write(UC_ARM64_REG_PC, x(30))

    # ------------------------------------------------------------ llamadas
    def call(self, off, args=(), count=0):
        uc = self.uc
        for i, a in enumerate(args):
            uc.reg_write(UC_ARM64_REG_X0 + i, a & 0xFFFFFFFFFFFFFFFF)
        uc.reg_write(UC_ARM64_REG_SP, STACK + STACK_SIZE - 64)
        uc.reg_write(UC_ARM64_REG_X30, EXIT)
        try:
            uc.emu_start(BASE + off, EXIT, count=count)
        except UcError as e:
            pc = uc.reg_read(UC_ARM64_REG_PC)
            raise GuestError(f"Unicorn: {e} en pc=0x{pc:x} (offset 0x{pc - BASE:x})") from None
        if self._exc:
            e, self._exc = self._exc, None
            raise e
        return uc.reg_read(UC_ARM64_REG_X0)

    _exc = None

    def export(self, name):
        for nm, value, shndx, _ in self.elf.syms:
            if nm == name and shndx != 0:
                return value
        raise KeyError(name)


if __name__ == "__main__":
    # Autoprueba: descomprimir un asset con lzma_alone (por nombre, targets/<versión>.toml).
    import os
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from target import default_addr
    lzma_alone = default_addr("lzma_alone")
    so, path = sys.argv[1], sys.argv[2]
    o = Oracle(so)
    src = open(path, "rb").read()
    n, = struct.unpack_from("<Q", src, 5)
    s, dst = o.alloc(len(src)), o.alloc(n)
    o.write(s, src)
    ok = o.call(lzma_alone, [s, len(src), dst, n]) & 0xFF
    import hashlib
    print(ok, n, hashlib.sha256(o.read(dst, n)).hexdigest())
