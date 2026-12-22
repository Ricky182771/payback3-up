#!/usr/bin/env python3
"""sigs.py — firmas C de los imports del juego, sacadas de las cabeceras del NDK (M3, tarea 2).

Compila tools/sigs/ndk_headers.h con el clang del NDK (-ast-dump=json) y, para cada función que
importa el .so (más las de JNIEnv/JavaVM, que se llaman por tabla), escribe una línea

    SIG(nombre, "ret", "args", variádica, índice_del_formato)

en runtime/sigs.inc. Lo usan las dos bandas:
  * la traza (runtime/trace.cpp): cómo resumir cada argumento y el retorno;
  * el oráculo del teléfono: qué imports puede reenviar a la bionic real.
Códigos de tipo (un carácter por argumento):
  v void  b bool/char  h short  i int/enum  u unsigned  l long/long long/ssize_t/off_t
  L unsigned long/size_t  f float  d double  D long double
  s const char* (se registra el contenido)  w const wchar_t*  F FILE*  c puntero a función
  p cualquier otro puntero (se normaliza)  S struct por valor (no soportado)  V va_list
índice_del_formato: argumento con el formato printf/scanf (-1 si no hay).

Uso: python3 -I tools/py/sigs.py NDK SO runtime/sigs.inc
"""
import json
import re
import subprocess
import sys
from pathlib import Path

INT = {"int": "i", "unsigned int": "u", "long": "l", "long long": "l", "unsigned long": "L", "unsigned long long": "L",
       "short": "h", "unsigned short": "h", "char": "b", "signed char": "b", "unsigned char": "b", "bool": "b", "_Bool": "b",
       "wchar_t": "i", "float": "f", "double": "d", "long double": "D", "void": "v"}
FORMAT_FUNCS = {"printf": 0, "fprintf": 1, "sprintf": 1, "snprintf": 2, "vfprintf": 1, "vasprintf": 1, "swprintf": 2,
                "fscanf": 1, "sscanf": 1, "__android_log_print": 2, "__android_log_assert": 2, "syslog": 1}


ENUMS = set()


def kind(t):
    t = t.strip()
    if t in ("va_list", "__builtin_va_list", "__va_list", "struct __va_list", "std::__va_list"):
        return "V"
    t = re.sub(r"\b(__restrict|restrict|volatile|_Nonnull|_Nullable|_Null_unspecified)\b", "", t)
    t = re.sub(r"\s+", " ", t).strip()
    if "(*)" in t or t.endswith(")"):
        return "c"
    if t.endswith("*"):
        base = t[:-1].strip()
        if base in ("const char", "char const"):
            return "s"
        if base in ("const wchar_t", "wchar_t const"):
            return "w"
        if base in ("FILE", "struct __sFILE", "__sFILE"):
            return "F"
        return "p"
    if t.startswith("enum ") or t.startswith("const enum ") or t in ENUMS:
        return "i"
    t = t.replace("const ", "")
    if t in INT:
        return INT[t]
    if t.startswith("struct ") or t.startswith("union "):
        return "S"
    return "?"


def main():
    ndk, so, out = sys.argv[1], sys.argv[2], sys.argv[3]
    clangxx = Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang++"
    hdr = Path(__file__).resolve().parent.parent / "sigs/ndk_headers.h"
    ast = subprocess.run([str(clangxx), "-x", "c++", "-fsyntax-only", "-DVK_USE_PLATFORM_ANDROID_KHR", "-Xclang", "-ast-dump=json",
                          str(hdr)], capture_output=True, text=True, check=True).stdout
    want = set()
    rd = subprocess.run(["llvm-readelf", "--dyn-syms", "-W", so], capture_output=True, text=True, check=True).stdout
    for line in rd.splitlines():
        p = line.split()
        if len(p) >= 8 and p[6] == "UND" and p[3] in ("FUNC", "NOTYPE"):
            want.add(p[7].split("@")[0])
    sigs, typedefs = {}, {}
    jni = {}   # campos de JNINativeInterface / JNIInvokeInterface (punteros a función)

    def fn_sig(qual, params, variadic):
        ret = qual.split("(")[0]
        return kind(desugar(ret)), "".join(kind(desugar(p)) for p in params), variadic

    def desugar(t):
        t = re.sub(r"\s+", " ", re.sub(r"\b(__restrict|restrict|volatile|_Nonnull|_Nullable|_Null_unspecified)\b", "", t)).strip()
        for _ in range(4):
            m = re.match(r"^(const )?([A-Za-z_][A-Za-z0-9_]*)( ?\*+)?$", t)
            if not m or m.group(2) not in typedefs:
                break
            t = (m.group(1) or "") + typedefs[m.group(2)] + (m.group(3) or "")
        return t

    # Todas las declaraciones del árbol (también las de extern "C" { } y espacios de nombres).
    objs, stack = [], [json.loads(ast)]
    while stack:
        o = stack.pop()
        objs.append(o)
        if o.get("kind") in ("TranslationUnitDecl", "LinkageSpecDecl", "NamespaceDecl"):
            stack.extend(reversed(o.get("inner", [])))
    for o in objs:
        if o.get("kind") == "EnumDecl" and o.get("name"):
            ENUMS.add(o["name"])
        if o.get("kind") == "TypedefDecl":
            t = o["type"].get("desugaredQualType") or o["type"]["qualType"]
            typedefs.setdefault(o["name"], t)
    for o in objs:
        k = o.get("kind")
        if k == "FunctionDecl" and o.get("name") in want and o["name"] not in sigs:
            params = [p["type"].get("desugaredQualType") or p["type"]["qualType"] for p in o.get("inner", []) if p.get("kind") == "ParmVarDecl"]
            sigs[o["name"]] = fn_sig(o["type"].get("desugaredQualType") or o["type"]["qualType"], params, bool(o.get("variadic")))
        elif k == "CXXRecordDecl" and o.get("name") in ("JNINativeInterface", "JNIInvokeInterface"):
            for f in o.get("inner", []):
                if f.get("kind") != "FieldDecl":
                    continue
                q = f["type"]["qualType"]
                m = re.match(r"(.*)\(\*\)\((.*)\)$", q)
                if not m:
                    continue
                args = [a.strip() for a in m.group(2).split(",")] if m.group(2).strip() else []
                var = bool(args) and args[-1] == "..."
                args = [a for a in args if a != "..."]
                jni[o["name"] + "::" + f["name"]] = (kind(desugar(m.group(1))), "".join(kind(desugar(a)) for a in args), var)
    missing = sorted(want - set(sigs))
    with open(out, "w") as f:
        f.write("// Nombres y tipos (un carácter cada uno) de las funciones de libc, libm, Android, OpenSL, Vulkan y JNI que hacen falta: interfaces\n"
                "// públicas de Android, no código. Lo escribe tools/py/sigs.py a partir de las cabeceras del NDK; ahí están los códigos de tipo.\n")
        f.write("// SIG(nombre, retorno, argumentos, variádica, índice del formato)\n")
        for name in sorted(sigs):
            r, a, v = sigs[name]
            f.write(f'SIG("{name}", "{r}", "{a}", {int(v)}, {FORMAT_FUNCS.get(name, -1)})\n')
        for name in sorted(jni):
            r, a, v = jni[name]
            pre = "JavaVM::" if name.startswith("JNIInvoke") else "JNIEnv::"
            f.write(f'SIG("{pre}{name.split("::")[1]}", "{r}", "{a}", {int(v)}, -1)\n')
    print(f"sigs: {len(sigs)} de {len(want)} imports con firma, {len(jni)} funciones JNI; sin firma: {' '.join(missing)}")


if __name__ == "__main__":
    main()
