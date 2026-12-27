"""Importación de APK a través del servidor ADB local."""
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import time
import uuid
import zipfile
import zlib
from contextlib import ExitStack, contextmanager, suppress
from pathlib import Path, PurePosixPath

import apk
import configuracion


SERVIDOR_LOCAL = ("127.0.0.1", 5037)
PAQUETE = apk.PACKAGE
NOMBRE_APK = re.compile(r"(?:base|split_[a-zA-Z0-9_.-]+)\.apk")
# En Windows, ADB se baja de Google si el usuario acepta. El paquete no lo incluye: la licencia del SDK no deja redistribuirlo.
ADB_GOOGLE = "https://dl.google.com/android/repository/platform-tools_r37.0.3-win.zip"
ADB_GOOGLE_SHA256 = "89d108360a3bf2924d3bea837239edaccc22fd6ff5befd3787c4348a9fe4f09d"
ADB_ARCHIVOS = ("adb.exe", "AdbWinApi.dll", "AdbWinUsbApi.dll", "NOTICE.txt", "source.properties")
# Segundos de espera según lo que diga ADB. "" es sin teléfono: en Windows, el servidor recién abierto tarda más en verlo.
ESPERAS = {"": 8 if os.name == "nt" else 2, "offline": 5, "authorizing": 10, "connecting": 10, "unauthorized": 60}
RUTA_INSTALACION = re.compile(r"/(?:data/app|mnt/expand/[a-zA-Z0-9-]+/app)/[a-zA-Z0-9_./~+=-]+")


class ErrorAdb(configuracion.ErrorConfig):
    def __init__(self, codigo, mensaje):
        super().__init__("adb_" + codigo, mensaje)


class TransporteAdb(OSError):
    pass


class Conexion:
    def __init__(self, canal, control):
        self.canal = canal
        self.control = control
        canal.settimeout(0.2)

    def leer(self, cantidad):
        limite = time.monotonic() + 15
        partes = bytearray()
        while len(partes) < cantidad:
            self.control.comprobar()
            if time.monotonic() >= limite:
                raise TransporteAdb("Tiempo de espera de ADB agotado.")
            try:
                bloque = self.canal.recv(cantidad - len(partes))
            except socket.timeout:
                continue
            if not bloque:
                raise TransporteAdb("Conexión cerrada.")
            partes.extend(bloque)
        return bytes(partes)

    def texto(self):
        try:
            n = int(self.leer(4), 16)
        except ValueError as exc:
            raise TransporteAdb("Respuesta ADB inválida.") from exc
        return self.leer(n).decode("utf-8", "replace")

    def servicio(self, nombre):
        pedido = nombre.encode("ascii")
        self.control.comprobar()
        self.canal.sendall(f"{len(pedido):04x}".encode("ascii") + pedido)
        estado = self.leer(4)
        if estado != b"OKAY":
            if estado == b"FAIL":
                self.texto()
            raise TransporteAdb("El servidor ADB rechazó la solicitud.")


def conectar(direccion):
    if isinstance(direccion, tuple):
        return socket.create_connection(direccion, timeout=0.2)
    canal = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        canal.settimeout(0.2)
        canal.connect(direccion)
    except OSError:
        canal.close()
        raise
    return canal


def abrir_servicio(direccion, control, servicio):
    with conectar(direccion) as canal:
        adb = Conexion(canal, control)
        adb.servicio(servicio)
        return adb.texto()


@contextmanager
def servidor(motor, control, ejecutable):
    # Un cliente adb de otra versión podría reiniciar un servidor ajeno.
    # Los servicios de lectura se abren en su socket sin ejecutar ese cliente.
    try:
        abrir_servicio(SERVIDOR_LOCAL, control, "host:version")
    except OSError as exc:
        # Windows reintenta antes de rechazar: ahí se agota el tiempo de espera.
        if not isinstance(exc, (ConnectionRefusedError, *((TimeoutError,) if os.name == "nt" else ()))):
            raise
    else:
        yield SERVIDOR_LOCAL
        return

    if os.name == "nt":   # sin sockets abstractos: el servidor normal de adb, que se cierra al terminar
        import windows
        r = subprocess.run([ejecutable, "start-server"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           creationflags=windows.SIN_VENTANA, timeout=30)
        if r.returncode:
            raise ErrorAdb("servidor", "No se pudo iniciar el servidor local de ADB.")
        try:
            yield SERVIDOR_LOCAL
        finally:
            with suppress(OSError, subprocess.TimeoutExpired):
                subprocess.run([ejecutable, "kill-server"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               creationflags=windows.SIN_VENTANA, timeout=10)
        return

    nombre = "payback3-up-" + uuid.uuid4().hex
    direccion = "\0" + nombre   # Socket abstracto de Linux, exclusivo de esta importación.
    orden = [sys.executable, "-I", os.path.realpath(motor.__file__), "--hijo", str(os.getpid()),
             ejecutable, "-L", "localabstract:" + nombre, "server", "nodaemon"]
    env = dict(os.environ, ADB_MDNS="0", ADB_MDNS_AUTO_CONNECT="0", ADB_LOCAL_TRANSPORT_MAX_PORT="0")
    with subprocess.Popen(orden, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL, start_new_session=True) as proceso:
        try:
            limite = time.monotonic() + 4
            while True:
                control.comprobar()
                try:
                    with conectar(direccion):
                        break
                except OSError as exc:
                    if proceso.poll() is not None or time.monotonic() >= limite:
                        raise ErrorAdb("servidor", "No se pudo iniciar el servidor local de ADB.") from exc
                control.cancelada.wait(0.1)
            yield direccion
        finally:
            try:
                os.killpg(proceso.pid, signal.SIGTERM)
                proceso.wait(timeout=1)
            except subprocess.TimeoutExpired:
                with suppress(ProcessLookupError):
                    os.killpg(proceso.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass


def telefono(direccion, ui):
    control = ui.control
    inicio, avisado = time.monotonic(), False
    while True:
        texto = abrir_servicio(direccion, control, "host:devices-l")
        lineas = [linea.split() for linea in texto.splitlines() if linea.strip()]
        estado = lineas[0][1] if lineas and len(lineas[0]) > 1 else ""
        if len(lineas) > 1 or time.monotonic() - inicio >= ESPERAS.get(estado, 0):
            break
        if estado == "unauthorized" and not avisado:
            ui.etapa("adb-autorizar", "Desbloquea el teléfono y acepta la depuración USB…")
            avisado = True
        control.cancelada.wait(0.2)
    if not lineas:
        raise ErrorAdb("sin_telefono", "Conecta el teléfono por USB y activa la depuración USB." +
                       (" Si ya lo hiciste, instala el controlador USB de la marca del teléfono." if os.name == "nt" else ""))
    if len(lineas) != 1:
        raise ErrorAdb("varios", "Hay varios dispositivos ADB conectados. Deja conectado solo el teléfono que quieres usar.")
    dispositivo = lineas[0]
    estado = dispositivo[1] if len(dispositivo) > 1 else ""
    if estado == "unauthorized":
        raise ErrorAdb("sin_autorizar", "Desbloquea el teléfono y acepta la autorización de depuración USB.")
    if estado != "device":
        raise ErrorAdb("no_disponible", "ADB detectó un dispositivo inaccesible. Revisa la conexión y los permisos USB.")
    # ADB con libusb puede omitir usb: en devices -l. Rechaza los formatos
    # que usa para emuladores locales, TCP y servicios de depuración inalámbrica.
    serial = dispositivo[0]
    if serial.startswith("emulator-") or ":" in serial or serial.rstrip(".").endswith(".local"):
        raise ErrorAdb("sin_telefono", "Conecta el teléfono por USB y activa la depuración USB.")
    id_ = next((campo for campo in dispositivo[2:] if re.fullmatch(r"transport_id:\d+", campo)), "")
    if not id_:
        raise ErrorAdb("servidor", "El servidor de ADB no identifica el transporte. Actualiza Android Platform Tools.")
    return id_.split(":")[1]


@contextmanager
def dispositivo(direccion, id_, control, servicio):
    with conectar(direccion) as canal:
        adb = Conexion(canal, control)
        adb.servicio("host:transport-id:" + id_)
        adb.servicio(servicio)
        yield adb


def rutas_apk(direccion, id_, control):
    stdout = bytearray()
    with dispositivo(direccion, id_, control, "shell,v2,raw:pm path " + PAQUETE) as adb:
        while True:
            canal, n = struct.unpack("<BI", adb.leer(5))
            if n > 65536 or len(stdout) + n > 128 * 1024:
                raise TransporteAdb("Respuesta de pm path demasiado grande.")
            datos = adb.leer(n)
            if canal == 3 and n == 1:
                if datos != b"\0" and stdout:
                    raise TransporteAdb("Android no pudo listar los APK.")
                break
            if canal == 1:
                stdout.extend(datos)
            elif canal != 2:
                raise TransporteAdb("Respuesta de pm path inválida.")
    lineas = stdout.decode("utf-8", "replace").splitlines()
    if not lineas:
        raise ErrorAdb("sin_juego", "Payback 3 no está instalado en el teléfono.")
    rutas = {}
    padres = set()
    for linea in lineas:
        prefijo, separador, remoto = linea.strip().partition(":")
        ruta = PurePosixPath(remoto)
        if (prefijo != "package" or not separador or not RUTA_INSTALACION.fullmatch(remoto)
                or not ruta.parent.name.startswith(PAQUETE + "-") or ".." in ruta.parts
                or not NOMBRE_APK.fullmatch(ruta.name) or ruta.name in rutas):
            raise ErrorAdb("partes", "Android devolvió una lista de APK incompleta o inválida.")
        padres.add(ruta.parent)
        rutas[ruta.name] = remoto
    if len(padres) != 1 or "base.apk" not in rutas:
        raise ErrorAdb("partes", "Falta el APK base o las partes pertenecen a instalaciones distintas.")
    return rutas


def copiar_apk(direccion, id_, control, remoto, local):
    nombre = remoto.encode("ascii")
    with dispositivo(direccion, id_, control, "sync:") as adb, local.open("xb") as destino:
        adb.canal.sendall(struct.pack("<4sI", b"RECV", len(nombre)) + nombre)
        while True:
            tipo, n = struct.unpack("<4sI", adb.leer(8))
            if tipo == b"DONE" and not n:
                return
            if tipo == b"FAIL" and n <= 65536:
                adb.leer(n)
                raise ErrorAdb("partes", "Android no pudo entregar una de las partes de los APK.")
            if tipo != b"DATA" or not 0 < n <= 65536:
                raise TransporteAdb("Transferencia ADB incompleta.")
            destino.write(adb.leer(n))


def verificar_apk(motor, control, ruta):
    try:
        with zipfile.ZipFile(ruta) as z:
            manifiesto = apk.manifest(z.read("AndroidManifest.xml"))
            if manifiesto.get("package") != PAQUETE:
                raise ValueError()
            if ruta.name == "base.apk":
                if "split" in manifiesto:
                    raise ValueError()
            elif ruta.name != f"split_{manifiesto.get('split')}.apk":
                raise ValueError()
            for entrada in z.infolist():
                if entrada.is_dir():
                    continue
                with z.open(entrada) as archivo:
                    while archivo.read(motor.MB):
                        control.comprobar()
            return manifiesto.get("versionName")
    except (ValueError, KeyError, IndexError, struct.error, zipfile.BadZipFile, EOFError, zlib.error,
            NotImplementedError, RuntimeError) as exc:
        raise ErrorAdb("partes", "Un APK copiado está incompleto o no corresponde a la instalación de Payback 3.") from exc


def descargar(motor, ui, direccion, temporal):
    control = ui.control
    id_ = telefono(direccion, ui)
    rutas = rutas_apk(direccion, id_, control)
    nombres = ["base.apk", *sorted(set(rutas) - {"base.apk"})]
    progreso = ui.progreso("adb-copiar", "Copiando y verificando los APK del teléfono…")
    progreso(0, len(nombres))
    for hecho, nombre in enumerate(nombres, 1):
        local = temporal / nombre
        copiar_apk(direccion, id_, control, rutas[nombre], local)
        version = verificar_apk(motor, control, local)
        if nombre == "base.apk":
            try:
                motor.comprobar_version_apk(version)
            except motor.ApkInvalido as exc:
                raise ErrorAdb("version", str(exc)) from exc
        progreso(hecho, len(nombres), f"{hecho} / {len(nombres)} APK")
    if rutas != rutas_apk(direccion, id_, control):
        raise ErrorAdb("partes", "Cambió la instalación del teléfono durante la copia. Vuelve a importar.")
    try:
        with ExitStack() as recursos:
            version, so, _ = motor.leer_apk(ui, temporal, None, recursos)
        motor.elegir_version(version, so)
    except motor.ApkInvalido as exc:
        raise ErrorAdb("partes", "Faltan partes de los APK o el código no coincide con la versión oficial admitida.") from exc


def buscar_adb(motor):
    if ruta := shutil.which("adb"):
        return ruta
    propio = os.path.join(motor.DATOS, "platform-tools", "adb.exe")
    return propio if os.name == "nt" and os.path.isfile(propio) else None


def instalar(motor, ui):
    """Baja el ADB oficial de Google a la carpeta de datos. Solo en Windows y solo cuando el usuario lo acepta en la ventana."""
    ui.etapa("adb-descargar", "Descargando ADB de Google…")
    temporal, final = Path(motor.DATOS, ".platform-tools.tmp"), Path(motor.DATOS, "platform-tools")
    shutil.rmtree(temporal, ignore_errors=True)
    temporal.mkdir(parents=True)
    try:
        paquete = temporal / "platform-tools.zip"
        # El curl de Windows usa los certificados y el proxy del sistema; el Python incluido, no siempre.
        curl = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "curl.exe")
        try:
            r, salida = ui.control.ejecutar([curl, "--fail", "--silent", "--show-error", "--location", "--proto", "=https", "--retry", "2",
                                             "--connect-timeout", "20", "--max-time", "600", "--output", str(paquete), ADB_GOOGLE])
        except FileNotFoundError:
            r, salida = 1, "Falta curl.exe."
        if r:
            ui.registro(salida[-1000:])
            raise ErrorAdb("descarga", "No se pudo descargar ADB de Google. Revisa tu conexión e inténtalo otra vez.")
        if motor.huella_archivo(paquete) != ADB_GOOGLE_SHA256:
            raise ErrorAdb("descarga", "La descarga de ADB llegó dañada. Inténtalo otra vez.")
        with zipfile.ZipFile(paquete) as z:
            for nombre in ADB_ARCHIVOS:
                (temporal / nombre).write_bytes(z.read("platform-tools/" + nombre))
        paquete.unlink()
        motor.sincronizar(temporal, ui.control)
        shutil.rmtree(final, ignore_errors=True)
        motor.renombrar(temporal, final)
    finally:
        shutil.rmtree(temporal, ignore_errors=True)


def importar(motor, ui):
    ejecutable = buscar_adb(motor)
    if not ejecutable and os.name == "nt":
        raise ErrorAdb("descargable", "Para importar por USB hace falta ADB, una herramienta gratuita de Google.")
    if not ejecutable:
        raise ErrorAdb("sin_adb", "Instala ADB para importar por USB: android-tools en Fedora o adb en Debian y Ubuntu.")
    control = ui.control
    ui.etapa("adb-detectar", "Buscando el teléfono con ADB…")
    almacen = Path(motor.DATOS, "apk-adb")
    almacen.mkdir(exist_ok=True)
    temporal = almacen / ".entrada.tmp"
    final = almacen / uuid.uuid4().hex
    shutil.rmtree(temporal, ignore_errors=True)
    temporal.mkdir(mode=0o700)
    try:
        try:
            with servidor(motor, control, ejecutable) as direccion:
                descargar(motor, ui, direccion, temporal)
        except (TransporteAdb, ConnectionError, TimeoutError) as exc:
            raise ErrorAdb("desconexion", "Se perdió la comunicación con el teléfono o con ADB. Revisa el cable antes de reintentar.") from exc

        motor.sincronizar(temporal, control)
        control.comprobar()
        motor.renombrar(temporal, final)
        try:
            motor.sincronizar_carpeta(almacen)
            motor.escribir_json(motor.archivo_importacion(), {"ruta": str(final), "id": final.name, "origen": "adb"})
        except OSError:
            # Si se reemplazó el puntero antes de fallar fsync, sigue apuntando a una copia completa.
            if motor.importacion_pendiente().get("ruta") != str(final):
                shutil.rmtree(final)
                Path(motor.archivo_importacion() + ".tmp").unlink(missing_ok=True)
            raise
    finally:
        shutil.rmtree(temporal, ignore_errors=True)
