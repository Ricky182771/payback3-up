"""enlace.py BUILD LIB LLVM_AR LLVM_STRIP — de la orden con que ninja enlaza pb3_m4.exe y pb3_cache.exe saca lo que hay que repartir para
que el lanzador las repita en la PC del usuario, con el código del juego en lugar de la tabla vacía (CMakeFiles/pb3.dir).
Escribe LIB/*.a y LIB/<programa>.enlace (un argumento por línea; {lib} es la carpeta)."""
import os
import shutil
import subprocess
import sys

build, lib, ar, strip = sys.argv[1:]
os.makedirs(lib)
copiadas = {}
for programa in ("pb3_cache", "pb3_m4"):
    ordenes = subprocess.run(["ninja", "-C", build, "-t", "commands", programa + ".exe"], check=True, capture_output=True, text=True).stdout
    orden = ordenes.splitlines()[-1].split()
    objetos = [a for a in orden if a.endswith((".obj", ".res"))]
    runtime = [o for o in objetos if o.startswith(("CMakeFiles/rt_pb3.dir/", "CMakeFiles/guest_bionic.dir/"))]
    propios = [o for o in objetos if o not in runtime and not o.startswith("CMakeFiles/pb3.dir/")]
    assert runtime and propios and len(objetos) == len(runtime) + len(propios) + 1, "ha cambiado cómo se enlaza el port"
    # Enteros (--whole-archive): en COFF un símbolo débil sin definir no saca del archivo el objeto que lo define.
    for nombre, lista in (("libpb3_rt.a", runtime), (f"lib{programa}.a", propios)):
        destino = os.path.join(lib, nombre)
        if not os.path.exists(destino):
            subprocess.run([ar, "qcsD", destino, *lista], cwd=build, check=True)
    argumentos = ["-Wl,--whole-archive", "{lib}/libpb3_rt.a", f"{{lib}}/lib{programa}.a", "-Wl,--no-whole-archive"]
    for a in orden[orden.index(programa + ".exe") + 1:]:
        if a.endswith(".a") and not a.startswith("-"):
            origen = os.path.join(build, a)
            nombre = os.path.basename(a)
            assert copiadas.setdefault(nombre, os.path.realpath(origen)) == os.path.realpath(origen), nombre
            shutil.copyfile(origen, os.path.join(lib, nombre))
            argumentos.append("{lib}/" + nombre)
        elif a.startswith("-l") and a not in argumentos:
            argumentos.append(a)
        elif not (a in argumentos or a in ("&&", ":") or a.startswith("-Wl,--out-implib") or a.startswith("-Wl,--major-image-version")):
            raise SystemExit(f"argumento de enlace desconocido: {a}")
    with open(os.path.join(lib, programa + ".enlace"), "w", newline="\n") as f:
        f.write("\n".join(argumentos) + "\n")
for f in os.listdir(lib):
    if f.endswith(".a"):
        subprocess.run([strip, "-g", os.path.join(lib, f)], check=True)
