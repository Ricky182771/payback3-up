"""Mantenimiento del lanzador. Las operaciones sobre archivos usan el bloqueo del juego."""
import ctypes
import errno
import hashlib
import json
import os
import re
import shlex
import shutil
import stat
import uuid
from contextlib import nullcontext
from datetime import datetime
from pathlib import Path

import configuracion

ES_WINDOWS = os.name == "nt"
if ES_WINDOWS:
    import windows


ID_RESPALDO = re.compile(r"\d{8}-\d{6}-[0-9a-f]{12}")
GRUPOS = {
    "limpiar": ("obra", "lib", "bc7", "juego", "radio"),
    "reconstruir": ("obra", "lib"),
}


def carpeta_usuario(motor, nombre, defecto):
    """Lee la configuración de xdg-user-dirs sin ejecutar el contenido del archivo."""
    if ES_WINDOWS:
        return Path(windows.imagenes() if nombre == "PICTURES" and windows.imagenes() else Path(motor.HOME, defecto))
    try:
        config = Path(motor.CONFIG).parent / "user-dirs.dirs"
        for linea in config.read_text(encoding="utf-8").splitlines():
            linea = linea.strip()
            if linea.startswith(f"XDG_{nombre}_DIR="):
                valor, = shlex.split(linea.partition("=")[2], comments=True)
                if valor.startswith("$HOME/") or valor == "$HOME":
                    return Path(motor.HOME + valor[5:])
                if Path(valor).is_absolute():
                    return Path(valor)
    except (OSError, ValueError):
        pass
    return Path(motor.HOME, defecto)


def fotos(motor):
    datos = Path(os.environ.get("PB3_DATA") or Path(motor.PARTIDAS, "data"))
    carpeta = carpeta_usuario(motor, "PICTURES", "Pictures")
    if ruta := os.environ.get("PB3_FOTO_DIR"):
        return Path(ruta).absolute()
    return carpeta / "Payback 3" if carpeta.is_dir() else datos / "fotos"


def carpetas(motor):
    return {"partidas": Path(motor.PARTIDAS), "fotos": fotos(motor),
            "registros": Path(motor.ESTADO, "registros")}


def abrir_carpeta(motor, nombre):
    if not isinstance(nombre, str) or nombre not in carpetas(motor):
        raise configuracion.ErrorConfig("invalida", "Carpeta desconocida.")
    ruta = carpetas(motor)[nombre]
    ruta.mkdir(parents=True, exist_ok=True)
    return ruta


def huella(valor):
    return hashlib.sha256(json.dumps(valor, sort_keys=True).encode()).hexdigest()


def respaldos(motor):
    return Path(motor.DATOS, "respaldos", "partidas")


def plan(motor, accion):
    protegidas = [*carpetas(motor).values(), Path(motor.PARTIDAS, "data", "fotos"),
                  Path(motor.DATOS, "juego"), Path(motor.PORT_TOML), respaldos(motor)]
    protegidas.extend(Path(os.environ[v]).absolute() for v in ("PB3_DATA", "PB3_EXT", "PB3_CONFIG")
                      if os.environ.get(v))
    protegidas = [r.resolve() for r in protegidas]
    entradas, revision = [], []
    for grupo in GRUPOS[accion]:
        for nombre in (grupo, f".{grupo}.limpieza"):
            ruta = Path(motor.CACHE, nombre)
            if ruta.is_symlink():
                raise configuracion.ErrorConfig("carpeta", "Hay un enlace en la carpeta de caché. Revísalo antes de continuar.")
            if not ruta.exists():
                continue
            real = ruta.resolve()
            if any(real.is_relative_to(r) or r.is_relative_to(real) for r in protegidas):
                raise configuracion.ErrorConfig("carpeta", "Las carpetas de caché y de datos personales coinciden. Revisa sus ubicaciones.")
            st = ruta.stat()
            tam = motor.bytes_en_disco(ruta)
            entradas.append({"id": grupo, "ruta": str(ruta), "bytes": tam})
            revision.append((str(ruta), st.st_dev, st.st_ino, st.st_mtime_ns, tam))
    return {"entradas": entradas, "revision": huella(revision)}


def borrar_cache(motor, control, entradas):
    # Cada árbol sale de su ruta habitual de una vez. Si se interrumpe el borrado,
    # el árbol apartado aparece en la siguiente vista previa.
    rutas = [Path(e["ruta"]) for e in entradas]
    for ruta in sorted(rutas):
        control.comprobar()
        if ruta.name.startswith("."):
            apartada = ruta
        else:
            apartada = ruta.with_name(f".{ruta.name}.limpieza")
            motor.renombrar(ruta, apartada)
        motor.sincronizar_carpeta(ruta.parent)
        if apartada.is_dir():
            shutil.rmtree(apartada)
        else:
            apartada.unlink()


def verificar_rutas_partidas(motor):
    raiz = Path(motor.PARTIDAS)
    if ES_WINDOWS:
        windows.recuperar_intercambio(raiz)
    repositorio = respaldos(motor)
    config = Path(os.environ.get("PB3_CONFIG") or motor.PORT_TOML)
    if (any(os.environ.get(var) for var in ("PB3_DATA", "PB3_EXT")) or
            raiz.is_symlink() or repositorio.resolve() != Path(motor.DATOS).resolve() / "respaldos" / "partidas" or
            any(r.resolve().is_relative_to(raiz.resolve()) for r in (config, Path(motor.PORT_TOML)))):
        raise configuracion.ErrorConfig("carpeta", "Usa las carpetas de partidas del lanzador para respaldar y restaurar.")
    return raiz


def recorrer(raiz, control, excluir, destino=None):
    """Inventario de directorios y SHA-256 de archivos regulares, con copia opcional."""
    inventario = {}
    if not raiz.exists():
        return inventario

    def visitar(ruta, relativa):
        control.comprobar()
        if relativa in excluir:
            return
        modo = ruta.lstat().st_mode
        if stat.S_ISDIR(modo):
            if relativa != Path("."):
                inventario[relativa.as_posix()] = None
                if destino is not None:
                    (destino / relativa).mkdir()
            for entrada in sorted(ruta.iterdir()):
                visitar(entrada, relativa / entrada.name)
        elif stat.S_ISREG(modo):
            suma = hashlib.sha256()
            salida = (destino / relativa).open("xb") if destino is not None else nullcontext()
            with salida as copia, ruta.open("rb") as fuente:
                while bloque := fuente.read(1 << 20):
                    control.comprobar()
                    if copia is not None:
                        copia.write(bloque)
                    suma.update(bloque)
            inventario[relativa.as_posix()] = suma.hexdigest()
        else:
            raise configuracion.ErrorConfig("partidas", "Hay un enlace o un archivo especial dentro de las partidas.")
    if not raiz.is_dir() or raiz.is_symlink():
        raise configuracion.ErrorConfig("partidas", "La carpeta de partidas no es válida.")
    visitar(raiz, Path("."))
    return inventario


def fotos_en_partidas(motor, raiz):
    excluidas = {Path("data/fotos")}
    foto = fotos(motor)
    for ruta in (foto.absolute(), foto.resolve()):
        base = raiz.resolve()
        if ruta == base or base.is_relative_to(ruta):
            raise configuracion.ErrorConfig("carpeta", "Configura carpetas distintas para las partidas y las fotos.")
        if ruta.is_relative_to(base):
            excluidas.add(ruta.relative_to(base))
    return excluidas


def limpiar_temporal(ruta):
    if ruta.is_dir() and not ruta.is_symlink():
        shutil.rmtree(ruta)
    else:
        ruta.unlink(missing_ok=True)


def respaldar(motor, control):
    raiz = verificar_rutas_partidas(motor)
    destino = respaldos(motor)
    destino.mkdir(parents=True, exist_ok=True, mode=0o700)
    tmp = destino / ".respaldo.tmp"
    limpiar_temporal(tmp)
    fecha = datetime.now().astimezone()
    nombre = fecha.strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:12]
    tmp.mkdir(mode=0o700)
    try:
        datos = tmp / "partidas"
        datos.mkdir()
        originales = recorrer(raiz, control, fotos_en_partidas(motor, raiz), datos)
        if originales != recorrer(datos, control, set()):
            raise configuracion.ErrorConfig("partidas", "La copia no coincide con las partidas.")
        motor.escribir_json(str(tmp / "respaldo.json"),
                            {"formato": 1, "id": nombre, "fecha": fecha.isoformat(), "archivos": originales})
        motor.sincronizar(tmp, control)
        control.comprobar()
        motor.renombrar(tmp, destino / nombre)
        motor.sincronizar_carpeta(destino)
    finally:
        limpiar_temporal(tmp)
    return nombre


def manifiesto(motor, nombre):
    if not isinstance(nombre, str) or not ID_RESPALDO.fullmatch(nombre):
        return {}
    ruta = respaldos(motor) / nombre
    ficha = ruta / "respaldo.json"
    if ruta.is_symlink() or ficha.is_symlink():
        return {}
    datos = motor.leer_json(ficha)
    if (datos.get("id") == nombre and datos.get("formato") == 1 and isinstance(datos.get("fecha"), str)
            and isinstance(datos.get("archivos"), dict) and (ruta / "partidas").is_dir()):
        return datos
    return {}


def listar_respaldos(motor):
    verificar_rutas_partidas(motor)
    ruta = respaldos(motor)
    if not ruta.is_dir():
        return []
    return [{"id": r.name, "fecha": d["fecha"]} for r in sorted(ruta.iterdir(), reverse=True)
            if (d := manifiesto(motor, r.name))]


def intercambiar(a, b):
    if ES_WINDOWS:
        return windows.intercambiar(a, b)
    # POSIX rename no puede reemplazar un directorio lleno. En Linux se publica
    # la partida con renameat2, en el mismo sistema de archivos.
    libc = ctypes.CDLL(None, use_errno=True)
    if not hasattr(libc, "renameat2"):
        raise OSError(errno.ENOSYS, "renameat2")
    if libc.renameat2(-100, os.fsencode(a), -100, os.fsencode(b), 2) != 0:  # AT_FDCWD, RENAME_EXCHANGE
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error))


def restaurar(motor, control, nombre):
    raiz = verificar_rutas_partidas(motor)
    ficha = manifiesto(motor, nombre)
    if not ficha:
        raise configuracion.ErrorConfig("respaldo", "Elige un respaldo creado por el lanzador.")
    origen = respaldos(motor) / nombre / "partidas"
    excluidas = fotos_en_partidas(motor, raiz)
    if any(Path(r).is_relative_to(foto) for r in ficha["archivos"] for foto in excluidas):
        raise configuracion.ErrorConfig("respaldo", "El respaldo incluye una carpeta reservada para fotos.")
    tmp = raiz.with_name(".partidas-restauracion.tmp")
    limpiar_temporal(tmp)
    tmp.mkdir(mode=0o700)
    try:
        if (ficha["archivos"] != recorrer(origen, control, set(), tmp) or
                ficha["archivos"] != recorrer(tmp, control, set())):
            raise configuracion.ErrorConfig("respaldo", "El respaldo está incompleto o cambió desde que se creó.")
        previo = respaldar(motor, control)
        for foto in sorted(excluidas):
            actual = raiz / foto
            nueva = tmp / foto
            if actual.exists() or actual.is_symlink():
                if not actual.is_dir() or actual.is_symlink():
                    raise configuracion.ErrorConfig("carpeta", "La carpeta de fotos no es válida.")
            if actual.is_dir() and not nueva.exists():
                nueva.mkdir(parents=True)
                recorrer(actual, control, set(), nueva)
        motor.sincronizar(tmp, control)
        control.comprobar()
        if raiz.exists():
            intercambiar(raiz, tmp)
        else:
            motor.renombrar(tmp, raiz)
        motor.sincronizar_carpeta(raiz.parent)
    finally:
        limpiar_temporal(tmp)
    return previo


def diagnostico(motor):
    """Formato de lista permitida. No incorpora TOML, registros ni salida de herramientas."""
    fase, _ = motor.estado_instalacion()
    versiones = ", ".join(motor.versiones_admitidas())
    hay = {nombre: shutil.which(nombre) for nombre in (("adb",) if ES_WINDOWS else ("clang++", "ld.lld", "vulkaninfo", "adb"))}
    if ES_WINDOWS:
        import importar_adb
        hay["adb"] = importar_adb.buscar_adb(motor)
        hay["compilador"] = os.path.isfile(windows.compilador(motor.PREFIX))
    herramientas = ", ".join(f"{nombre}={'sí' if esta else 'no'}" for nombre, esta in hay.items())
    return (f"Payback 3 UP {motor.VERSION_PORT}\nVersiones admitidas: {versiones}\n"
            f"Estado: {fase}\nRAM instalada: {motor.memoria_mb('MemTotal', 0)} MiB\n"
            f"Herramientas: {herramientas}")
