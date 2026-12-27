#!/usr/bin/env python3
"""Importa APK sintéticos desde un servidor ADB simulado. No abre el socket de ADB real."""
import json
import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import uuid
import zipfile
from hashlib import sha256
from pathlib import Path

MOTOR = Path(sys.argv.pop(1)).resolve()
PAQUETE = "net.apex_designs.pb3"
LOCAL = "lib/arm64-v8a/libpayback3.so"
ABI = "split_config.arm64_v8a.apk"
IDIOMA = "split_config.es.apk"
BINARIO = b"Codigo sintetico para la prueba"

ARRANQUE = """
import runpy, sys, types
motor, direccion = sys.argv[1:]
sys.argv = [motor]
modulo = types.SimpleNamespace(**runpy.run_path(motor, run_name='motor_prueba'))
import importar_adb, protocolo
importar_adb.SERVIDOR_LOCAL = "\\0" + direccion
sys.exit(protocolo.iniciar(modulo, "adb-importar", None))
"""

ADB = r'''#!/usr/bin/python3 -I
import os
import socket
import struct
import sys
import time
from pathlib import Path

_, op, direccion, servicio, modo = sys.argv
assert (op, servicio, modo) == ("-L", "server", "nodaemon")
_, nombre = direccion.split(":", 1)
caso = os.environ["PRUEBA_ADB"]
raiz = Path(os.environ["PRUEBA_ADB_RAIZ"])
(raiz / "socket").write_text(nombre)
paquete = "net.apex_designs.pb3"
base = "/data/app/~~prueba/net.apex_designs.pb3-prueba/"
abi = "split_config.arm64_v8a.apk"
idioma = "split_config.es.apk"
nombres = ["base.apk", idioma] if caso == "sin-arm64" else ["base.apk", abi, idioma]
pm = 0

def registro(texto):
    with (raiz / "ordenes").open("a") as f:
        print(texto, file=f)

def leer(canal, n):
    datos = bytearray()
    while len(datos) < n:
        trozo = canal.recv(n-len(datos))
        if not trozo:
            raise EOFError
        datos.extend(trozo)
    return bytes(datos)

def pedir(canal):
    texto = leer(canal, int(leer(canal, 4), 16)).decode()
    registro(texto)
    return texto

def texto(canal, datos):
    canal.sendall(f"{len(datos):04x}".encode() + datos)

def shell(canal, id_, datos):
    canal.sendall(struct.pack("<BI", id_, len(datos)) + datos)

def sync(canal, tipo, datos):
    canal.sendall(struct.pack("<4sI", tipo, len(datos)) + datos)

with socket.socket(socket.AF_UNIX) as servidor:
    servidor.bind("\0" + nombre)
    servidor.listen()
    while True:
        cliente, _ = servidor.accept()
        with cliente as canal:
            try:
                orden = pedir(canal)
                canal.sendall(b"OKAY")
                if orden == "host:version":
                    texto(canal, b"0029")
                    continue
                if orden == "host:devices-l":
                    dispositivos = {
                        "sin-telefono": "",
                        "sin-autorizar": "usb-A unauthorized usb:1-1 transport_id:7\n",
                        "varios": "usb-A device transport_id:7\nusb-B device transport_id:9\n",
                        "offline": "usb-A offline transport_id:7\n",
                        "emulador": "emulator-5554 device transport_id:7\n",
                        "inalambrico": "192.0.2.1:5555 device transport_id:7\n",
                    }
                    salida = dispositivos.get(caso, "usb-A device usb:1-1 transport_id:7\n")
                    texto(canal, salida.encode())
                    continue
                assert orden == "host:transport-id:7", orden
                orden = pedir(canal)
                canal.sendall(b"OKAY")
                if orden == "shell,v2,raw:pm path " + paquete:
                    pm += 1
                    if caso == "sin-juego":
                        shell(canal, 3, b"\1")
                    else:
                        rutas = nombres[:-1] if caso == "actualizacion" and pm == 2 else nombres
                        if caso == "ruta-ajena":
                            shell(canal, 1, b"package:/sdcard/base.apk\n")
                        else:
                            shell(canal, 1, "".join(f"package:{base}{n}\n" for n in rutas).encode())
                        shell(canal, 3, b"\0")
                    continue
                assert orden == "sync:", orden
                tipo, n = struct.unpack("<4sI", leer(canal, 8))
                remoto = leer(canal, n).decode()
                nombre = remoto.removeprefix(base)
                assert tipo == b"RECV" and nombre in nombres, (tipo, remoto)
                registro("RECV " + nombre)
                if caso == "parte-ausente" and nombre == idioma:
                    sync(canal, b"FAIL", b"file missing")
                    continue
                datos = (raiz / nombre).read_bytes()
                if nombre == abi and caso in ("desconexion", "cancelar"):
                    sync(canal, b"DATA", datos[:64])
                    registro("parcial")
                    if caso == "cancelar":
                        time.sleep(20)
                    continue
                for p in range(0, len(datos), 64):
                    sync(canal, b"DATA", datos[p:p+64])
                sync(canal, b"DONE", b"")
            except (EOFError, BrokenPipeError, ConnectionResetError):
                continue
'''


def manifest(atributos):
    """Un AXML mínimo fabricado para probar lector, nombres de split y versión."""
    cadenas = []
    for clave, valor in atributos.items():
        cadenas.extend((clave, valor))
    offsets, datos = [], bytearray()
    for cadena in cadenas:
        texto = cadena.encode()
        offsets.append(len(datos))
        datos += bytes([len(texto), len(texto)]) + texto + b"\0"
    inicio = 28 + 4 * len(cadenas)
    tabla = struct.pack("<HHIIIIII", 1, 28, inicio + len(datos), len(cadenas), 0, 0x100, inicio, 0)
    tabla += struct.pack("<" + "I" * len(cadenas), *offsets) + datos
    count = len(atributos)
    elemento = struct.pack("<HHIII", 0x102, 16, 36 + 20 * count, 1, 0xffffffff)
    elemento += struct.pack("<IIHHHHHH", 0xffffffff, 0, 20, 20, count, 0, 0, 0)
    for i in range(count):
        elemento += struct.pack("<IIIII", 0xffffffff, i * 2, i * 2 + 1, 0x03000008, i * 2 + 1)
    payload = tabla + elemento
    return struct.pack("<HHI", 3, 8, 8 + len(payload)) + payload


class AdbLanzador(unittest.TestCase):
    def setUp(self):
        temporal = tempfile.TemporaryDirectory()
        self.addCleanup(temporal.cleanup)
        self.raiz = Path(temporal.name)
        self.telefono = self.raiz / "telefono"
        self.telefono.mkdir()
        self.bin = self.raiz / "bin"
        self.bin.mkdir()
        self.adb = self.bin / "adb"
        self.adb.write_text(ADB)
        self.adb.chmod(0o755)
        self.xdg = self.raiz / "DATA/payback3"
        self.datos = self.xdg / "apk-adb"
        self.puntero = self.xdg / "importacion.json"
        share = self.raiz / "share/payback3-up"
        share.mkdir(parents=True)
        shutil.copytree(MOTOR.parents[1] / "share/payback3-up/py", share / "py")
        (share / "VERSION").write_text("0.8.3-prueba\n")
        (share / "targets").mkdir()
        (share / "targets/3.0.6.meta").write_text(
            f"pb3-meta 1\nversion 3.0.6\nso_sha256 {sha256(BINARIO).hexdigest()}\nso_bytes {len(BINARIO)}\n"
            "[funciones] 0\n[saltos] 0\n[enganches] 0\n[calientes] 0\n[valores] 0\n")
        self.servidor = "adb-prueba-compartido-" + uuid.uuid4().hex
        self.env = dict(os.environ, HOME=str(self.raiz), PB3_PREFIX=str(self.raiz), PATH=str(self.bin),
                        PRUEBA_ADB_RAIZ=str(self.telefono), PB3_LANZADOR_STDIN="1",
                        **{f"XDG_{k}_HOME": str(self.raiz / k) for k in ("DATA", "CACHE", "CONFIG", "STATE")})

    def sembrar(self, caso):
        for nombre in ("base.apk", ABI, IDIOMA):
            attrs = {"package": PAQUETE}
            if nombre == "base.apk":
                attrs["versionName"] = {"version": "9.9.9", "version-antigua": "3.0.5"}.get(caso, "3.0.6")
            else:
                attrs["split"] = "otra" if caso == "manifiesto" and nombre == IDIOMA else nombre[6:-4]
            with zipfile.ZipFile(self.telefono / nombre, "w") as z:
                z.writestr("AndroidManifest.xml", manifest(attrs))
                if nombre == ABI:
                    z.writestr(LOCAL, BINARIO)
                elif nombre == "base.apk":
                    z.writestr("assets/sintetico.txt", "texto fabricado")

    def iniciar(self, caso):
        self.sembrar(caso)
        return subprocess.Popen([sys.executable, "-I", "-c", ARRANQUE, MOTOR, self.servidor],
                                env={**self.env, "PRUEBA_ADB": caso}, stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def terminar(self, p):
        # Mantiene stdin abierto hasta acabar, como QProcess durante una importación.
        p.wait(timeout=12)
        salida, error = p.communicate()
        mensajes = [json.loads(line) for line in salida.splitlines()]
        self.assertEqual(mensajes[-1]["tipo"], "fin", error.decode())
        self.assertEqual(mensajes[-1]["codigo"], p.returncode)
        return mensajes

    def socket_cerrado(self):
        f = self.telefono / "socket"
        if f.exists():
            with socket.socket(socket.AF_UNIX) as canal, self.assertRaises(ConnectionRefusedError):
                canal.connect("\0" + f.read_text())

    def ordenes(self):
        f = self.telefono / "ordenes"
        return f.read_text().splitlines() if f.exists() else []

    def test_importacion_completa(self):
        with self.iniciar("ok") as p:
            mensajes = self.terminar(p)
        self.assertEqual(mensajes[-1]["fase"], "pendiente")
        self.assertTrue(mensajes[-1]["adb"])
        ruta = Path(json.loads(self.puntero.read_text())["ruta"])
        self.assertEqual({f.name for f in ruta.iterdir()}, {"base.apk", ABI, IDIOMA})
        for apk in ruta.iterdir():
            self.assertEqual(apk.read_bytes(), (self.telefono / apk.name).read_bytes())
        self.assertEqual([dir_.name for dir_ in self.datos.iterdir()], [ruta.name])
        self.assertEqual([l for l in self.ordenes() if l.startswith("RECV")], ["RECV base.apk", "RECV " + ABI,
                                                                              "RECV " + IDIOMA])
        self.assertEqual(self.ordenes().count("shell,v2,raw:pm path " + PAQUETE), 2)
        self.socket_cerrado()

    def test_todos_los_errores(self):
        for caso, codigo in (("sin-telefono", "sin_telefono"), ("sin-autorizar", "sin_autorizar"),
                             ("varios", "varios"), ("offline", "no_disponible"), ("emulador", "sin_telefono"),
                             ("inalambrico", "sin_telefono"), ("sin-juego", "sin_juego"),
                             ("version", "version"), ("version-antigua", "version"), ("desconexion", "desconexion"),
                             ("sin-arm64", "partes"), ("parte-ausente", "partes"), ("manifiesto", "partes"),
                             ("actualizacion", "partes"), ("ruta-ajena", "partes"), ("sin-adb", "sin_adb")):
            with self.subTest(caso=caso):
                (self.telefono / "ordenes").unlink(missing_ok=True)
                if caso == "sin-adb":
                    self.adb.unlink()
                with self.iniciar(caso) as p:
                    mensajes = self.terminar(p)
                error = next(m for m in mensajes if m["tipo"] == "error")
                self.assertEqual(error["id"], "adb_" + codigo)
                self.assertFalse(self.puntero.exists())
                self.assertFalse(self.datos.exists() and any(self.datos.iterdir()))
                if codigo == "version":
                    self.assertEqual([l for l in self.ordenes() if l.startswith("RECV")], ["RECV base.apk"])
                if caso == "version-antigua":
                    self.assertIn("Actualiza el juego en Play Store a la 3.0.6", error["detalle"])
                if caso in ("sin-telefono", "sin-autorizar", "varios", "offline", "emulador", "inalambrico", "ruta-ajena", "sin-juego"):
                    self.assertFalse(any(l.startswith("RECV") for l in self.ordenes()))
                self.socket_cerrado()

    def test_cancelar_no_reemplaza_importacion_anterior(self):
        self.xdg.mkdir(parents=True)
        anterior = b'{"ruta": "/ficticia", "id": "anterior"}'
        self.puntero.write_bytes(anterior)
        with self.iniciar("cancelar") as p:
            limite = time.monotonic() + 6
            while "parcial" not in self.ordenes() and time.monotonic() < limite:
                time.sleep(0.02)
            self.assertIn("parcial", self.ordenes())
            p.send_signal(signal.SIGTERM)
            mensajes = self.terminar(p)
        self.assertEqual(mensajes[-1]["codigo"], 130)
        self.assertEqual(self.puntero.read_bytes(), anterior)
        self.assertFalse(any(self.datos.iterdir()))
        self.socket_cerrado()

    def test_deja_vivo_servidor_compartido(self):
        comando = [self.adb, "-L", "localabstract:" + self.servidor, "server", "nodaemon"]
        with subprocess.Popen(comando, env={**self.env, "PRUEBA_ADB": "ok"}) as p:
            try:
                limite = time.monotonic() + 4
                while not (self.telefono / "socket").exists() and time.monotonic() < limite:
                    time.sleep(0.02)
                with self.iniciar("ok") as importacion:
                    mensajes = self.terminar(importacion)
                self.assertEqual(mensajes[-1]["codigo"], 0)
                self.assertIsNone(p.poll())
                with socket.socket(socket.AF_UNIX) as canal:
                    canal.connect("\0" + self.servidor)
            finally:
                p.terminate()
                p.wait(timeout=4)


if __name__ == "__main__":
    unittest.main()
