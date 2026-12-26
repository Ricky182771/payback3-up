#!/usr/bin/env python3
"""Prueba el enlace y la reutilización de objetos sin APK ni Vulkan."""
import contextlib
import ctypes
import hashlib
import io
import json
import os
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest
import warnings
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


class CacheLanzador(unittest.TestCase):
    def test_runtime_cambia_sin_actualizar_version(self):
        with tempfile.TemporaryDirectory() as tmp:
            raiz = Path(tmp)
            entorno = {f"XDG_{nombre}_HOME": str(raiz / nombre) for nombre in ("DATA", "CACHE", "STATE", "CONFIG")}
            with (patch.dict(os.environ, {**entorno, "PB3_PREFIX": tmp, "PB3_TRABAJOS": "3"}),
                  contextlib.redirect_stdout(io.StringIO()), warnings.catch_warnings()):
                warnings.filterwarnings("ignore", category=ResourceWarning, message="unclosed file")
                self.comprobar_reenlace(raiz)

    def comprobar_reenlace(self, raiz):
        share = raiz / "share/payback3"
        version = "3.0.5"
        for d in ("include", "targets", "py"):
            (share / d).mkdir(parents=True)
        for modulo in ("apk.py", "meta.py"):
            shutil.copyfile(ROOT / "tools/py" / modulo, share / "py" / modulo)
        for modulo in ("protocolo.py", "configuracion.py"):
            shutil.copyfile(ROOT / "tools/lanzador" / modulo, share / "py" / modulo)
        (share / "VERSION").write_text("0.8.3-11\n")
        (share / "include/recomp_rt.hpp").write_text("#define SUMANDO 10\n")

        recomp = raiz / "libexec/payback3/recomp"
        recomp.parent.mkdir(parents=True)
        recomp.write_text("""#!/usr/bin/python3
import sys
from pathlib import Path

salida = Path(sys.argv[-4]) / "recomp/all"
salida.mkdir(parents=True)
(salida / "funcs_0.cpp").write_text('''
#include <recomp_rt.hpp>
extern "C" int valor_runtime();
extern "C" int valor_enlazado() { return SUMANDO + valor_runtime(); }
''')
""")
        recomp.chmod(0o755)

        runtime = raiz / "lib64/payback3/libpb3_rt.a"
        runtime.parent.mkdir(parents=True)
        objeto = raiz / "runtime.o"

        def archivar(valor):
            subprocess.run(["clang++", "-x", "c++", "-fPIC", "-c", "-", "-o", str(objeto)],
                           input=f'extern "C" int valor_runtime() {{ return {valor}; }}\n', text=True, check=True)
            subprocess.run(["llvm-ar", "rcsD", str(runtime), str(objeto)], check=True)

        archivar(1)
        juego = raiz / "DATA/payback3/juego" / version
        juego.mkdir(parents=True)
        so = juego / "libpayback3.so"
        shutil.copyfile(objeto, so)
        sha = hashlib.sha256(so.read_bytes()).hexdigest()
        (share / "targets" / f"{version}.meta").write_text(
            f"pb3-meta 1\nversion {version}\nso_sha256 {sha}\nso_bytes {so.stat().st_size}\n"
            "[funciones] 0\n[saltos] 0\n[enganches] 0\n[calientes] 0\n[valores] 0\n")

        lanzador = raiz / "payback3"
        shutil.copyfile(ROOT / "tools/lanzador/payback3", lanzador)
        motor = runpy.run_path(str(lanzador))
        motor["escribir_json"](str(juego / "completo.json"), {"so_sha256": sha})
        marca = Path(motor["marca_texturas"](sha))
        marca.parent.mkdir(parents=True)
        marca.touch()
        antigua = Path(motor["CACHE"], "lib", f'{sha[:16]}-{motor["VERSION_PORT"]}', "libpb3.so")
        antigua.parent.mkdir(parents=True)
        antigua.touch()
        ui = motor["Interfaz"]()

        self.assertEqual(motor["estado_instalacion"](), ("pendiente", version))
        lib1 = motor["recompilar"](ui, version, str(juego))
        self.assertEqual(ctypes.CDLL(lib1).valor_enlazado(), 11)
        self.assertEqual(motor["estado_instalacion"](), ("lista", version))
        estado = subprocess.check_output([sys.executable, "-I", str(lanzador), "--lanzador-interno", "estado"],
                                         cwd=raiz, text=True)
        self.assertEqual(json.loads(estado.splitlines()[0])["fase"], "lista")

        anterior = runtime.stat()
        archivar(2)
        os.utime(runtime, ns=(anterior.st_atime_ns, anterior.st_mtime_ns))
        self.assertEqual(runtime.stat().st_size, anterior.st_size)
        self.assertEqual(motor["estado_instalacion"](), ("pendiente", version))
        with patch.object(ui.control, "ejecutar", wraps=ui.control.ejecutar) as ejecutar:
            lib2 = motor["recompilar"](ui, version, str(juego))
            self.assertEqual(ejecutar.call_count, 1)
            self.assertIn("-shared", ejecutar.call_args.args[0])
            self.assertNotEqual(lib1, lib2)
            self.assertEqual(ctypes.CDLL(lib2).valor_enlazado(), 12)
            self.assertEqual(motor["estado_instalacion"](), ("lista", version))
            self.assertEqual(motor["recompilar"](ui, version, str(juego)), lib2)
            self.assertEqual(ejecutar.call_count, 1)


if __name__ == "__main__":
    unittest.main()
