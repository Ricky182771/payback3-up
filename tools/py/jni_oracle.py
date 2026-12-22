#!/usr/bin/env python3
"""jni_oracle.py — JNI_OnLoad en Unicorn con el mismo JavaVM/JNIEnv falso que runtime/jni.cpp (tarea 8).

Ejecuta los constructores (como init_compare.py) y luego JNI_OnLoad(vm, NULL). Escribe:
  - SALIDA.bin: volcado PBM1 del segmento RW después de JNI_OnLoad (comparar con init_compare.py compare)
  - JNI.txt:    llamadas JNI y nativos registrados, en el MISMO formato que tests/test_init.cpp

Uso: python3 -I tools/py/jni_oracle.py libpayback3.so SALIDA.bin JNI.txt
"""
import re
import struct
import sys

sys.path.insert(0, __file__.rsplit("/", 1)[0])
from init_compare import sections, write_dump  # noqa: E402
from oracle import BASE, GuestError, Oracle  # noqa: E402
from unicorn import UC_PROT_ALL  # noqa: E402
from unicorn.arm64_const import UC_ARM64_REG_PC, UC_ARM64_REG_X0  # noqa: E402

JNI_AREA = 0x0D010000   # mismo valor que kOracleJni en runtime/jni.cpp
NAMES = open(__file__.rsplit("/", 3)[0] + "/runtime/jni_names.inc").read()
VM_NAMES = re.findall(r'^VM\("(\w+)"\)', NAMES, re.M)
ENV_NAMES = re.findall(r'^ENV\("(\w+)"\)', NAMES, re.M)


class JniOracle(Oracle):
    def __init__(self, so):
        super().__init__(so)
        self.log, self.natives, self.classes = [], [], []
        self.uc.mem_map(JNI_AREA, 0x1000, UC_PROT_ALL)
        self.write(JNI_AREA, struct.pack("<Q", JNI_AREA + 0x100))
        self.write(JNI_AREA + 0x10, struct.pack("<Q", JNI_AREA + 0x200))
        for base, prefix, names in ((0x100, "JavaVM::", VM_NAMES), (0x200, "JNIEnv::", ENV_NAMES)):
            for i, n in enumerate(names):
                if not n.startswith("reserved"):
                    self.write(JNI_AREA + base + 8 * i, struct.pack("<Q", self._handle(prefix + n)))

    def class_name(self, h):
        i = ((h & ~8) - 0x70000000) // 0x10
        return self.classes[i] if h >> 28 == 7 and 0 <= i < len(self.classes) else "?"

    def _on_import(self, uc, addr, size, user):
        k = (addr - 0x0E000000) // 16
        name = self.handle_names[k] if 0 <= k < len(self.handle_names) else ""
        if not name.startswith(("JNIEnv::", "JavaVM::")):
            return super()._on_import(uc, addr, size, user)
        fn, x, r = name.split("::")[1], self.x, 0
        line = fn + "("
        if fn == "GetEnv":
            self.write(x(1), struct.pack("<Q", JNI_AREA + 0x10))
            line += hex(x(2))
        elif fn == "FindClass":
            n = self.cstr(x(1))
            if n not in self.classes:
                self.classes.append(n)
            r = 0x70000000 + 0x10 * self.classes.index(n)
            line += f'"{n}"'
        elif fn == "NewGlobalRef":
            r = x(1) | 8
            line += hex(x(1))
        elif fn == "RegisterNatives":
            cls, n = self.class_name(x(1)), x(3) & 0xFFFFFFFF
            line += f"{cls}, {n}"
            for j in range(n):
                p, s, f = struct.unpack("<QQQ", self.read(x(2) + 24 * j, 24))
                nat = (cls, self.cstr(p), self.cstr(s), f)
                line += f", {{{nat[1]}, {nat[2]}, {hex(f - BASE)}}}"
                self.natives.append(nat)
        else:
            line += f"{hex(x(1))}, {hex(x(2))}, {hex(x(3))}"
        self.log.append(f"{line}) = {hex(r)}")
        uc.reg_write(UC_ARM64_REG_X0, r)
        uc.reg_write(UC_ARM64_REG_PC, x(30))


def main():
    so, out_bin, out_txt = sys.argv[1:4]
    o = JniOracle(so)
    secs = {n: (a, s) for n, a, s in sections(so)}
    arr, sz = secs[".init_array"]
    for i in range(sz // 8):
        fn, = struct.unpack("<Q", o.read(BASE + arr + 8 * i, 8))
        o.call(fn - BASE)
    r = o.call(o.export("JNI_OnLoad"), [JNI_AREA, 0])
    with open(out_txt, "w") as f:
        f.write(f"JNI_OnLoad = {r & 0xFFFFFFFF:#x}\n## llamadas\n")
        for line in o.log:
            f.write(line + "\n")
        f.write("## nativos\nclase\tnombre\tfirma\tdirección\n")
        for cls, n, s, fn in o.natives:
            f.write(f"{cls}\t{n}\t{s}\t{fn - BASE:#x}\n")
    lo, (bss, bss_size) = secs[".data.rel.ro"][0], secs[".bss"]
    write_dump(out_bin, lo, o.read(BASE + lo, bss + bss_size - lo), o.atexit)
    print(f"oráculo: JNI_OnLoad = {r & 0xFFFFFFFF:#x}; {len(o.log)} llamadas JNI, {len(o.natives)} nativos -> {out_txt}")


if __name__ == "__main__":
    try:
        main()
    except GuestError as e:
        sys.exit(f"oráculo: {e}")
