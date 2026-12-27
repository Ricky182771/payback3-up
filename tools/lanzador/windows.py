"""Lo que el motor del lanzador necesita de Windows: rutas, memoria, procesos y enlace del juego. En Linux no se carga."""
import ctypes
import hashlib
import json
import msvcrt
import os
import queue
import subprocess
import threading
import time
from ctypes import wintypes
from pathlib import Path

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
SIN_VENTANA = subprocess.CREATE_NO_WINDOW


def carpeta_conocida(guid):
    """SHGetKnownFolderPath: la carpeta de verdad, aunque el usuario la haya movido a OneDrive u otro disco."""
    import uuid

    class Guid(ctypes.Structure):
        _fields_ = [("d", ctypes.c_byte * 16)]

    shell, ole = ctypes.WinDLL("shell32"), ctypes.WinDLL("ole32")
    ole.CoTaskMemFree.argtypes = [ctypes.c_void_p]
    ruta = ctypes.c_wchar_p()
    g = Guid.from_buffer_copy(uuid.UUID(guid).bytes_le)
    try:
        if shell.SHGetKnownFolderPath(ctypes.byref(g), 0, None, ctypes.byref(ruta)) == 0:
            return ruta.value
    finally:
        ole.CoTaskMemFree(ruta)
    return None


def imagenes():
    return carpeta_conocida("33E28130-4E1E-4676-835A-98395C3BC3BB")


def base_datos():
    local = os.environ.get("LOCALAPPDATA") or carpeta_conocida("F1B32785-6FBA-4FCF-9D55-7B8E7F157091")
    return os.path.join(local or os.path.expanduser("~"), "payback3-up")


def idioma():
    nombre = ctypes.create_unicode_buffer(85)
    k32.GetUserDefaultLocaleName(nombre, 85)
    partes = nombre.value.split("-")
    if len(partes) >= 2 and len(partes[0]) == 2 and len(partes[-1]) == 2 and partes[-1].isalpha():
        return f"{partes[0].lower()}_{partes[-1].upper()}"
    return "en_US"


class _Memoria(ctypes.Structure):
    _fields_ = [("largo", wintypes.DWORD), ("carga", wintypes.DWORD), ("total", ctypes.c_uint64), ("libre", ctypes.c_uint64),
                ("resto", ctypes.c_uint64 * 5)]


def memoria_mb(campo, defecto):
    m = _Memoria(largo=ctypes.sizeof(_Memoria))
    if not k32.GlobalMemoryStatusEx(ctypes.byref(m)):
        return defecto
    return (m.total if campo == "MemTotal" else m.libre) >> 20


class _LimitesTrabajo(ctypes.Structure):   # JOBOBJECT_EXTENDED_LIMIT_INFORMATION
    _fields_ = [("t1", ctypes.c_int64), ("t2", ctypes.c_int64), ("banderas", wintypes.DWORD), ("min", ctypes.c_size_t), ("max", ctypes.c_size_t),
                ("procesos", wintypes.DWORD), ("afinidad", ctypes.c_size_t), ("prioridad", wintypes.DWORD), ("clase", wintypes.DWORD),
                ("io", ctypes.c_uint64 * 6), ("m1", ctypes.c_size_t), ("m2", ctypes.c_size_t), ("m3", ctypes.c_size_t), ("m4", ctypes.c_size_t)]


k32.CreateJobObjectW.restype = wintypes.HANDLE
k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
k32.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
k32.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
k32.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
k32.CloseHandle.argtypes = [wintypes.HANDLE]


class Trabajo:
    """Un grupo de procesos que muere con el lanzador, incluidos los que abra clang."""

    def __init__(self):
        self.h = k32.CreateJobObjectW(None, None)
        limites = _LimitesTrabajo(banderas=0x2000)   # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        if self.h and not k32.SetInformationJobObject(self.h, 9, ctypes.byref(limites), ctypes.sizeof(limites)):
            self.cerrar()

    def agregar(self, proceso):
        if self.h:
            k32.AssignProcessToJobObject(self.h, int(proceso._handle))

    def matar(self, proceso):
        if self.h:
            k32.TerminateJobObject(self.h, 1)
        if proceso.poll() is None:
            proceso.kill()

    def cerrar(self):
        if self.h:
            k32.CloseHandle(self.h)
            self.h = None


def bloquear(archivo):
    """Como flock(LOCK_EX | LOCK_NB): BlockingIOError si otro proceso lo tiene."""
    archivo.seek(0)
    try:
        msvcrt.locking(archivo.fileno(), msvcrt.LK_NBLCK, 1)
    except OSError as e:
        raise BlockingIOError(str(e)) from None


def ejecutar(control, orden, *, env=None, plazo=None, linea=None):
    # stdin cerrado: heredar la tubería de la ventana deja colgado al hijo mientras el motor la lee.
    limite = time.monotonic() + plazo if plazo else None
    salida, resto, cola = bytearray(), b"", queue.Queue()
    trabajo = Trabajo()

    def leer(tubo):
        while bloque := os.read(tubo.fileno(), 65536):
            cola.put(bloque)
        cola.put(None)

    try:
        with subprocess.Popen(orden, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              creationflags=SIN_VENTANA) as p:
            trabajo.agregar(p)
            hilo = threading.Thread(target=leer, args=(p.stdout,), daemon=True)
            hilo.start()
            try:
                while True:
                    control.comprobar()
                    if limite and time.monotonic() >= limite:
                        raise subprocess.TimeoutExpired(orden, plazo)
                    try:
                        bloque = cola.get(timeout=0.15)
                    except queue.Empty:
                        continue
                    if bloque is None:
                        break
                    salida.extend(bloque)
                    if linea:
                        *lineas, resto = (resto + bloque).split(b"\n")
                        for s in lineas:
                            linea(s.decode(errors="replace"))
                while p.poll() is None:
                    control.comprobar()
                    try:
                        p.wait(timeout=0.15)
                    except subprocess.TimeoutExpired:
                        if limite and time.monotonic() >= limite:
                            raise
                control.comprobar()
            except BaseException:
                trabajo.matar(p)
                p.wait()
                raise
            finally:
                hilo.join(timeout=5)
        return p.returncode, salida.decode(errors="replace")
    finally:
        trabajo.cerrar()


def sincronizar_fichero(ruta):
    with open(ruta, "r+b") as f:   # FlushFileBuffers pide permiso de escritura
        os.fsync(f.fileno())


def renombrar(origen, destino, intentos=40):
    """El antivirus o el indexador pueden tener abierto un momento lo que se acaba de escribir."""
    for i in range(intentos):
        try:
            return os.replace(origen, destino)
        except PermissionError:
            if i == intentos - 1:
                raise
            time.sleep(0.05 * min(i + 1, 10))


def intercambiar(a, b):
    """Cambia dos carpetas de lugar. Windows no puede hacerlo de una vez: si algo falla en medio, se deshace."""
    apartada = Path(a).with_name(Path(a).name + ".anterior")
    renombrar(a, apartada)
    try:
        renombrar(b, a)
    except OSError:
        renombrar(apartada, a)
        raise
    renombrar(apartada, b)


def recuperar_intercambio(a):
    apartada = Path(a).with_name(Path(a).name + ".anterior")
    if apartada.is_dir() and not Path(a).exists():
        renombrar(apartada, a)


# ---------------------------------------------------------------- el juego: un .exe con todo dentro
# Las mismas opciones con que se prueba el port (CMakeLists.txt, objetivo pb3). Se usa siempre el clang que viene con el lanzador.
ORDEN_C = ["{clang}", "--target=x86_64-w64-mingw32", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-D_CRT_SECURE_NO_WARNINGS", "-D_FILE_OFFSET_BITS=64",
           "-I{inc}/win", "-I{inc}", "-include", "{inc}/win/win_extras.hpp", "-O2", "-DNDEBUG", "-std=gnu++20", "-ffp-contract=off", "-g0", "{opt}",
           "-mfma", "-fno-strict-aliasing", "-fwrapv", "-Wno-unused-label", "-w"]
ORDEN_L = ["{clang}", "--target=x86_64-w64-mingw32", "-static", "-fuse-ld=lld", "-Wl,--stack,8388608"]
PROGRAMAS = ("pb3_cache", "pb3_m4")   # pb3_m4 al final: si está, el juego está entero


def compilador(prefijo):
    return os.path.join(prefijo, "llvm", "bin", "clang++.exe")


def huella_archivo(ruta):
    with open(ruta, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def huella(*entradas):
    return hashlib.sha256(json.dumps(entradas, sort_keys=True).encode()).hexdigest()


def rutas_recompilacion(motor, version, sha):
    clang = compilador(motor.PREFIX)
    if not os.path.isfile(clang):
        raise motor.Fallo("Falta el compilador que viene con el lanzador. Vuelve a instalar Payback 3 UP.")
    inc, lib = Path(motor.SHARE, "include"), Path(motor.LIB)
    objetos = huella(sha, huella_archivo(motor.versiones_admitidas()[version][0]), huella_archivo(motor.meta.__file__),
                     huella_archivo(motor.programa("recomp")), huella_archivo(clang), huella_archivo(os.path.join(motor.PREFIX, "llvm", "VERSION")),
                     [(p.relative_to(inc).as_posix(), huella_archivo(p)) for p in sorted(inc.rglob("*")) if p.is_file()], ORDEN_C)
    enlace = huella(objetos, ORDEN_L, PROGRAMAS, [(p.name, huella_archivo(p)) for p in sorted(lib.iterdir()) if p.is_file()])
    # Rutas cortas: 260 caracteres es el límite de muchos programas de Windows.
    return (clang, os.path.join(motor.CACHE, "obra", f"{sha[:16]}-{objetos[:16]}"),
            os.path.join(motor.CACHE, "lib", f"{sha[:16]}-{enlace[:16]}", "pb3_m4.exe"))


def enlazar(motor, ui, clang, lib, objetos):
    carpeta = os.path.dirname(lib)
    for nombre in PROGRAMAS:
        salida = os.path.join(carpeta, nombre + ".exe")
        # En un fichero: 180 rutas no caben en la línea de órdenes de Windows.
        with open(os.path.join(motor.LIB, nombre + ".enlace"), encoding="utf-8") as f:
            resto = [l.strip().replace("{lib}", motor.LIB.replace("\\", "/")) for l in f if l.strip()]
        argumentos = [a.format(clang=clang) for a in ORDEN_L[1:]] + ["-o", salida + ".tmp", *objetos, *resto]
        lista = os.path.join(carpeta, nombre + ".rsp")
        with open(lista, "w", encoding="utf-8") as f:
            f.write("\n".join('"' + a.replace("\\", "/") + '"' for a in argumentos))
        r, texto = ui.control.ejecutar([clang, "@" + lista])
        if r:
            raise motor.Fallo("No se ha podido enlazar el juego:\n" + texto[-1500:])
        sincronizar_fichero(salida + ".tmp")
        ui.control.comprobar()
        os.unlink(lista)
        renombrar(salida + ".tmp", salida)


def gpus(motor, control=None):
    """GPU de hardware con BC7, preguntando a Vulkan con pb3_config (vulkaninfo no viene con Windows)."""
    try:
        r, salida = (control or motor.Control()).ejecutar([motor.programa("pb3_config"), "gpu-bc7"], plazo=60)
    except subprocess.TimeoutExpired:
        raise motor.Fallo("Vulkan no respondió en 60 segundos. Actualiza el controlador de tu GPU.") from None
    if r:
        raise motor.Fallo("Vulkan no funciona en esta PC. Instala o actualiza el controlador de tu GPU desde la página de NVIDIA, AMD o Intel.")
    todas = [l.split("\t") for l in salida.splitlines() if l.count("\t") == 2]
    buenas = [n for n, bc7, hardware in todas if bc7 == "1" and hardware.strip() == "1"]
    if not buenas:
        raise motor.Fallo("Vulkan no encontró una GPU de hardware con compresión BC7. Actualiza el controlador de tu GPU.")
    return buenas


def perfil(motor):
    """El port.toml inicial, sobre los valores por defecto del port (en Linux lo hace scripts/paquete.sh)."""
    r = subprocess.run([motor.programa("pb3_config"), "defectos"], stdin=subprocess.DEVNULL, capture_output=True, creationflags=SIN_VENTANA)
    if r.returncode:
        raise motor.Fallo("No se pudo crear port.toml. Vuelve a instalar Payback 3 UP.")
    return (r.stdout.replace(b'\nmodo = "ventana"\n', b'\nmodo = "sin_bordes"\n').replace(b'\nidioma = "en_US"\n', b'\nidioma = "@IDIOMA@"\n')
            .replace(b'\nversion = "auto"\n', b'\nversion = "@VERSION@"\n'))


def cpu_compatible(motor):
    r = subprocess.run([motor.programa("pb3_config"), "cpu"], stdin=subprocess.DEVNULL, capture_output=True, creationflags=SIN_VENTANA)
    return r.returncode == 0
