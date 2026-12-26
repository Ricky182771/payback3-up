"""Lectura y guardado del port.toml a través del esquema del port."""
import errno
import hashlib
import json
import os
import re
import stat
import subprocess
import tomllib
from contextlib import contextmanager
from pathlib import Path
from tempfile import NamedTemporaryFile

if os.name == "nt":
    import msvcrt
else:
    import fcntl


class ErrorConfig(Exception):
    def __init__(self, codigo, mensaje):
        super().__init__(mensaje)
        self.codigo = codigo


def leer(ruta):
    try:
        return Path(ruta).read_bytes()
    except FileNotFoundError:
        return None


def revision(contenido):
    return "ausente" if contenido is None else hashlib.sha256(contenido).hexdigest()


@contextmanager
def bloqueo(ruta):
    """El port toma el mismo bloqueo al iniciar y lo conserva hasta que sale."""
    ruta.parent.mkdir(parents=True, exist_ok=True)
    with ruta.with_name(ruta.name + ".lock").open("a+b") as archivo:
        try:
            if os.name == "nt":
                archivo.seek(0)
                msvcrt.locking(archivo.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                fcntl.flock(archivo.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            if exc.errno not in (errno.EACCES, errno.EAGAIN, errno.EDEADLK):
                raise
            raise ErrorConfig("ocupada", "Cierra el juego antes de guardar la configuración.") from exc
        yield


def sincronizar_carpeta(ruta):
    if os.name != "nt":
        fd = os.open(ruta, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)


@contextmanager
def temporal(ruta, datos, permisos):
    # En el mismo directorio para que os.replace no atraviese sistemas de archivos.
    nombre = None
    try:
        with NamedTemporaryFile(dir=ruta.parent, prefix=f".{ruta.name}.", suffix=".tmp", delete=False) as archivo:
            nombre = Path(archivo.name)
            os.chmod(nombre, permisos)
            archivo.write(datos)
            archivo.flush()
            os.fsync(archivo.fileno())
        yield nombre
    finally:
        if nombre is not None:
            nombre.unlink(missing_ok=True)


def invocar(herramienta, accion, datos=b""):
    try:
        proceso = subprocess.run([herramienta, accion], input=datos, capture_output=True, check=False)
    except FileNotFoundError as exc:
        raise ErrorConfig("instalacion", "Falta pb3_config. Vuelve a construir o reinstala el port.") from exc
    if proceso.returncode != 0:
        raise ErrorConfig("invalida", proceso.stderr.decode("utf-8", "replace").strip() or
                          "No se pudo validar la configuración.")
    return proceso.stdout


def modelo(ruta, herramienta, inicial):
    actual = leer(ruta)
    datos = json.loads(invocar(herramienta, "leer", inicial if actual is None else actual))
    return dict(datos, revision=revision(actual))


def cambios_toml(cambios):
    if not isinstance(cambios, dict):
        raise ErrorConfig("invalida", "Se esperaba un objeto de cambios.")
    secciones = {}
    for clave, valor in cambios.items():
        if not re.fullmatch(r"[a-z_0-9]+(?:\.[a-z_0-9]+){1,2}", clave):
            raise ErrorConfig("invalida", "Nombre de opción inválido.")
        if type(valor) not in (bool, int, float, str, list) or (
                isinstance(valor, list) and any(not isinstance(i, str) for i in valor)):
            raise ErrorConfig("invalida", f"Valor no admitido para {clave}.")
        try:
            literal = json.dumps(valor, allow_nan=False, ensure_ascii=False)
            # DEL está permitido en JSON, pero requiere un escape en TOML.
            literal = literal.replace("\x7f", r"\u007f")
            literal.encode("utf-8")
        except (ValueError, UnicodeError) as exc:
            raise ErrorConfig("invalida", f"Valor no admitido para {clave}.") from exc
        seccion, opcion = clave.rsplit(".", 1)
        secciones.setdefault(seccion, []).append(f"{opcion} = {literal}\n")
    return "".join(f"[{seccion}]\n" + "".join(lineas) for seccion, lineas in secciones.items()).encode("utf-8")


def reemplazar(ruta, actual, nuevo, comprobar):
    if actual == nuevo:
        return
    ruta.parent.mkdir(parents=True, exist_ok=True)
    permisos = stat.S_IMODE(ruta.stat().st_mode) if actual is not None and ruta.exists() else 0o600
    with temporal(ruta, nuevo, permisos) as pendiente:
        if actual is not None:
            respaldo = ruta.with_name(ruta.name + ".bak")
            with temporal(respaldo, actual, permisos) as copia:
                comprobar()
                os.replace(copia, respaldo)
                sincronizar_carpeta(ruta.parent)
        comprobar()
        os.replace(pendiente, ruta)
        sincronizar_carpeta(ruta.parent)


def guardar(ruta, herramienta, inicial, esperada, cambios):
    patch = cambios_toml(cambios)
    with bloqueo(ruta):
        actual = leer(ruta)

        def comprobar():
            if revision(leer(ruta)) != esperada:
                raise ErrorConfig("conflicto", "port.toml cambió fuera del lanzador. Recárgalo para revisar los cambios.")

        comprobar()
        original = inicial if actual is None else actual
        nuevo = invocar(herramienta, "editar", original + b"\0" + patch) if patch else original
        if nuevo != original:
            try:
                tomllib.loads(nuevo.decode("utf-8-sig"))
            except (ValueError, UnicodeError) as exc:
                raise ErrorConfig("invalida", f"port.toml: {exc}") from exc
        # Construir la respuesta antes de publicar el nuevo archivo.
        datos = json.loads(invocar(herramienta, "leer", nuevo))
        comprobar()
        if nuevo != original:
            reemplazar(ruta, actual, nuevo, comprobar)
            actual = nuevo
        return dict(datos, revision=revision(actual))
