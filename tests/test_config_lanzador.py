#!/usr/bin/env python3
"""Pruebas del protocolo y del guardado. Recibe la ruta al payback3 del paquete."""
import errno
import json
import os
import signal
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/lanzador"))
import configuracion

MOTOR = Path(sys.argv.pop(1)).resolve()
BIN = MOTOR.parents[1] / "libexec/payback3/pb3_config"
ORIGINAL = ('# Configuración de José\r\n[ventana]\r\nancho = 1240 # original\r\n'
            '[teclas.a_pie]\r\nespecial = [\r\n    "G", # segundo botón\r\n    "Z",\r\n]\r\n'
            '[futura]\r\nopcion = { fecha = 2026-12-26, lugar = "México" }\r\n').encode("utf-8")


class ConfigLanzador(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        home = Path(tmp.name)
        self.ruta = home / "CONFIG/payback3/port.toml"
        self.ruta.parent.mkdir(parents=True)
        self.respaldo = self.ruta.with_name("port.toml.bak")
        self.env = dict(os.environ, HOME=str(home), USERPROFILE=str(home),
                        **{f"XDG_{key}_HOME": str(home / key) for key in ("CONFIG", "DATA", "CACHE", "STATE")})

    def protocolo(self, accion, peticion=None):
        entrada = json.dumps(peticion).encode() + b"\n" if peticion is not None else b""
        respuesta = subprocess.run([MOTOR, "--lanzador-interno", accion], input=entrada, capture_output=True,
                                   env=self.env, timeout=10)
        mensajes = [json.loads(line) for line in respuesta.stdout.splitlines()]
        self.assertEqual(mensajes[-1]["tipo"], "fin", respuesta.stderr.decode())
        self.assertEqual(mensajes[-1]["codigo"], respuesta.returncode)
        return mensajes[0]

    def guardar(self, revision, cambios):
        return self.protocolo("config-guardar", {"v": 1, "revision": revision, "cambios": cambios})

    def test_sin_cambios_y_respaldo(self):
        self.ruta.write_bytes(ORIGINAL)
        anterior = self.ruta.stat()
        modelo = self.protocolo("config-leer")
        self.assertEqual(modelo["tipo"], "configuracion")
        self.assertEqual(self.guardar(modelo["revision"], {})["revision"], modelo["revision"])
        self.assertEqual(self.ruta.read_bytes(), ORIGINAL)
        self.assertEqual(self.ruta.stat().st_mtime_ns, anterior.st_mtime_ns)
        self.assertFalse(self.respaldo.exists())
        cambiado = self.guardar(modelo["revision"], {"ventana.ancho": 1500, "teclas.a_pie.especial": ["Y", "U"],
                                                    "gpu.dispositivo": "Gráficos de José"})
        self.assertEqual(cambiado["tipo"], "configuracion")
        self.assertEqual(self.respaldo.read_bytes(), ORIGINAL)
        guardado = self.ruta.read_bytes()
        self.assertIn(b'ancho = 1500 # original\r\n', guardado)
        self.assertIn('    # segundo botón\r\n    "Y", "U"\r\n'.encode(), guardado)
        self.assertIn(ORIGINAL.split(b'[futura]')[1], guardado)
        self.assertIn('dispositivo = "Gráficos de José"\r\n'.encode(), guardado)

    def test_ausente_y_valores_invalidos(self):
        ausente = self.protocolo("config-leer")
        self.assertEqual(ausente["revision"], "ausente")
        self.assertEqual(self.guardar("ausente", {})["revision"], "ausente")
        self.assertFalse(self.ruta.exists())
        for invalido in ("1200", 5, [1100], True):
            self.assertEqual(self.guardar("ausente", {"ventana.ancho": invalido})["id"], "invalida")
            self.assertFalse(self.ruta.exists())
        self.assertEqual(self.guardar("ausente", {"ventana.ancho": 1366})["tipo"], "configuracion")
        self.assertTrue(self.ruta.exists())
        self.assertFalse(self.respaldo.exists())
        self.ruta.write_bytes(b"[ventana]\nancho = 12\n")
        invalido = self.protocolo("config-leer")
        self.assertIn("ventana.ancho", invalido["errores"])
        self.assertEqual(self.guardar(invalido["revision"], {"ventana.ancho": 1280})["tipo"], "configuracion")

    def test_cambio_externo_y_bloqueo(self):
        self.ruta.write_bytes(ORIGINAL)
        revision = self.protocolo("config-leer")["revision"]
        with configuracion.bloqueo(self.ruta):
            self.assertEqual(self.guardar(revision, {"ventana.ancho": 1500})["id"], "ocupada")
        cambiado = ORIGINAL + b"# cambio externo\r\n"
        self.ruta.write_bytes(cambiado)
        self.assertEqual(self.guardar(revision, {"ventana.ancho": 1500})["id"], "conflicto")
        self.assertEqual(self.ruta.read_bytes(), cambiado)
        self.assertFalse(self.respaldo.exists())

    def test_disco_lleno(self):
        self.ruta.write_bytes(ORIGINAL)
        revision = configuracion.revision(ORIGINAL)
        with patch.object(configuracion.os, "fsync", side_effect=OSError(errno.ENOSPC, "sin espacio al sincronizar")):
            with self.assertRaises(OSError) as error:
                configuracion.guardar(self.ruta, BIN, b"", revision, {"ventana.ancho": 1500})
            self.assertEqual(error.exception.errno, errno.ENOSPC)
        self.assertEqual(self.ruta.read_bytes(), ORIGINAL)
        self.assertFalse(self.respaldo.exists())
        for destino in (self.respaldo, self.ruta):
            reemplazar = os.replace

            def sin_espacio(origen, final):
                if final == destino:
                    raise OSError(errno.ENOSPC, "sin espacio")
                reemplazar(origen, final)

            with patch.object(configuracion.os, "replace", side_effect=sin_espacio):
                with self.assertRaises(OSError) as error:
                    configuracion.guardar(self.ruta, BIN, b"", revision, {"ventana.ancho": 1500})
                self.assertEqual(error.exception.errno, errno.ENOSPC)
            self.assertEqual(self.ruta.read_bytes(), ORIGINAL)
            self.assertFalse(list(self.ruta.parent.glob("*.tmp")))

    @unittest.skipUnless(hasattr(signal, "SIGKILL"), "SIGKILL es de POSIX")
    def test_sigkill_en_el_guardado(self):
        self.ruta.write_bytes(ORIGINAL)
        revision = configuracion.revision(ORIGINAL)
        cuerpo = """
import os, signal, sys
from pathlib import Path
import configuracion

reemplazar = os.replace
ruta = Path(sys.argv[1])
def interrumpir(origen, destino):
    if destino == ruta and sys.argv[4] == 'antes':
        os.kill(os.getpid(), signal.SIGKILL)
    reemplazar(origen, destino)
    if destino == ruta:
        os.kill(os.getpid(), signal.SIGKILL)

configuracion.os.replace = interrumpir
configuracion.guardar(ruta, Path(sys.argv[2]), b'', sys.argv[3], {'ventana.ancho': 1500})
"""
        for momento in ("antes", "despues"):
            proceso = subprocess.run([sys.executable, "-c", cuerpo, str(self.ruta), str(BIN), revision, momento],
                                     cwd=Path(configuracion.__file__).parent, env=self.env, timeout=10)
            self.assertEqual(proceso.returncode, -signal.SIGKILL)
            self.assertEqual(self.respaldo.read_bytes(), ORIGINAL)
            esperado = ORIGINAL if momento == "antes" else ORIGINAL.replace(b"ancho = 1240", b"ancho = 1500")
            self.assertEqual(self.ruta.read_bytes(), esperado)
        modelo = self.protocolo("config-leer")
        self.assertEqual(self.guardar(modelo["revision"], {"ventana.ancho": 1366})["tipo"], "configuracion")


if __name__ == "__main__":
    unittest.main()
