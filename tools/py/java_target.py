#!/usr/bin/env python3
"""java_target.py — qué contesta PaybackActivity a lo que el juego le pregunta por JNI, recién creada (M7).

Los fakes (runtime/android/jni.cpp) devuelven el valor neutro de lo que no conocen. Eso falla con los campos que nacen con
otro valor: con 0 en GMS_getLastInviteVariant, la 3.0.2 reiniciaba el nivel en cada frame (M4). Aquí se leen del Java que
deja jadx. De cada método que el .so nombra y devuelve algo:
  ("campo", valor)   solo devuelve un campo: su valor inicial;
  ("cuerpo", hash)   hace algo más: hay que leerlo. El hash dice si ha cambiado entre versiones.

Uso: java_target.py PaybackActivity.java libpayback3.so
"""
import hashlib
import re
import sys

JNI = {"int": "I", "boolean": "Z", "float": "F", "double": "D", "long": "J", "void": "V", "byte": "B", "char": "C", "short": "S",
       "String": "Ljava/lang/String;", "File": "Ljava/io/File;", "Context": "Landroid/content/Context;"}
METHOD = re.compile(r"^    (?:@\w+\n    )*(?:(?:public|private|protected|static|final|synchronized) )*([\w.\[\]]+) (\w+)\(([^)]*)\)[^;{]*\{\n(.*?)^    \}", re.M | re.S)
FIELD = re.compile(r"^    (?:(?:public|private|protected|static|final|volatile|transient) )*([\w.\[\]<>]+) (\w+)(?: = ([^;]+))?;", re.M)


def sig(t):
    t = t.strip()
    return "[" + sig(t[:-2]) if t.endswith("[]") else JNI.get(t, "L" + t + ";")


def number(v):
    v = (v or "0").strip()
    if v in ("true", "false"):
        return int(v == "true")
    m = re.fullmatch(r"(-?[\d.]+)[fFLdD]?", v)
    return None if not m else float(m[1]) if "." in m[1] else int(m[1])


def methods(java, so):
    text = open(java).read()
    names = set(re.findall(rb"\0([A-Za-z]\w{3,60})(?=\0)", so))
    fields = {n: v for _, n, v in FIELD.findall(text)}
    for body in re.findall(r"^    public PaybackActivity\(\) \{\n(.*?)^    \}", text, re.M | re.S):
        fields.update(re.findall(r"^        this\.(\w+) = ([^;]+);", body, re.M))
    out = {}
    for ret, name, args, body in METHOD.findall(text):
        if name.encode() not in names or ret == "void":
            continue
        key = f"{name} ({''.join(sig(a.strip().rsplit(' ', 1)[0].replace('final ', '')) for a in args.split(',') if a.strip())}){sig(ret)}"
        flat = re.sub(r"\s+", " ", body).strip()
        flat = re.sub(r"synchronized \([^)]*\) \{ (.*) \}$", r"\1", flat)
        flat = re.sub(r"^\w+ (\w+); (.*)", r"\2", flat)                                   # int i; ... i = this.x; ... return i;
        m = (re.fullmatch(r"return this\.(\w+)(?:\.booleanValue\(\))?;", flat)
             or re.fullmatch(r"\w+ (?P<v>\w+) = this\.(\w+);(?: this\.\w+ = [^;]+;)? return (?P=v);", flat)
             or re.fullmatch(r"(?P<v>\w+) = this\.(\w+);(?: this\.\w+ = [^;]+;)? return (?P=v);", flat))
        f = m.groups()[-1] if m else None
        v = number(re.sub(r"^Boolean\.(TRUE|FALSE)$", lambda q: q[1].lower(), fields[f] or "0")) if f in fields else None
        const = re.fullmatch(r"return (\S+);", flat)
        if v is None and const:
            v = number(const[1])
        if sig(ret)[0] in "[L":   # cadenas y objetos: nulo o "" al principio, que es lo que ya hacen los fakes
            v = 0 if v == 0 or f in fields and fields[f] in (None, "null", '""') else None
        out[key] = ("campo", v) if v is not None else ("cuerpo", hashlib.sha256(flat.encode()).hexdigest()[:12])
    return out


if __name__ == "__main__":
    for k, (how, v) in sorted(methods(sys.argv[1], open(sys.argv[2], "rb").read()).items()):
        print(f"{how}\t{v}\t{k}")
