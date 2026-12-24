"""Ventana GTK. Cada operación del motor tiene su propio proceso."""
import json
import os
import signal
import sys
from pathlib import Path
from threading import Thread

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")
from gi.repository import Gdk, Gio, GLib, Gtk, Pango


REQUISITOS = {"cpu": "Procesador", "gpu": "Vulkan", "herramientas": "Compilador", "ram": "Memoria", "disco": "Disco"}


def etiqueta(texto="", estilo=None):
    label = Gtk.Label(label=texto, xalign=0, wrap=True, wrap_mode=Pango.WrapMode.WORD_CHAR)
    if estilo:
        label.add_css_class(estilo)
    return label


def boton(texto, accion):
    b = Gtk.Button(label=texto, use_underline=True)
    b.connect("clicked", accion)
    return b


class Ventana(Gtk.ApplicationWindow):
    def __init__(self, app, lanzador, ruta):
        super().__init__(application=app, title="Payback 3 UP", default_width=640, default_height=550)
        self.lanzador = lanzador
        self.ruta_nueva = os.path.abspath(ruta) if ruta else None
        self.ultima_carpeta = os.path.expanduser("~")
        self.estado = {}
        self.requisitos = {}
        self.accion = None
        self.proceso = None
        self.resultado = None
        self.mensaje = ""
        self.aviso = ""
        self.registro = None
        self.cancelando = False
        self.cerrando = False
        self.comprobado = False
        self.pulsar = False
        self.connect("close-request", self.cerrar)

        self.version = etiqueta()
        self.titulo = etiqueta(estilo="etapa")
        self.detalle = etiqueta()
        self.seleccion = etiqueta()
        self.seleccion.set_selectable(True)
        self.avance = Gtk.ProgressBar()
        self.avance.set_show_text(False)
        self.aviso_label = etiqueta()
        self.error_label = etiqueta(estilo="mensaje-error")
        self.error_label.set_selectable(True)

        self.archivo = boton("Elegir _archivo…", lambda _: self.elegir(False))
        self.carpeta = boton("Elegir _carpeta…", lambda _: self.elegir(True))
        importacion = Gtk.Box(spacing=8)
        for b in (self.archivo, self.carpeta):
            importacion.append(b)

        self.campos = {k: etiqueta("Comprobando…") for k in REQUISITOS}
        self.plan = etiqueta()
        tabla = Gtk.Grid(column_spacing=20, row_spacing=8)
        for fila, (k, nombre) in enumerate(REQUISITOS.items()):
            columna = etiqueta(nombre)
            columna.set_valign(Gtk.Align.START)
            tabla.attach(columna, 0, fila, 1, 1)
            self.campos[k].set_hexpand(True)
            tabla.attach(self.campos[k], 1, fila, 1, 1)
        tabla.attach(self.plan, 0, len(REQUISITOS), 2, 1)
        self.comprobar = boton("Volver a _comprobar", lambda _: self.iniciar("requisitos"))
        self.comprobar.set_halign(Gtk.Align.START)
        desplazable = Gtk.ScrolledWindow(hscrollbar_policy=Gtk.PolicyType.NEVER, vexpand=True)
        cuerpo = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        cuerpo.add_css_class("cuerpo")
        for widget in (self.titulo, self.detalle, self.seleccion, self.avance, importacion, self.aviso_label,
                       self.error_label, Gtk.Separator(), etiqueta("Requisitos del equipo", "seccion"), tabla, self.comprobar):
            cuerpo.append(widget)
        desplazable.set_child(cuerpo)

        self.ver_registro = boton("Ver _registro", self.abrir_registro)
        self.cancelar = boton("_Cancelar", lambda _: self.cancelar_operacion())
        self.principal = boton("_Preparar", self.activar)
        self.principal.add_css_class("suggested-action")
        self.set_default_widget(self.principal)
        pie = Gtk.Box(spacing=8)
        pie.add_css_class("pie")
        separador = Gtk.Box(hexpand=True)
        for widget in (self.ver_registro, separador, self.cancelar, self.principal):
            pie.append(widget)

        cabecera = Gtk.HeaderBar()
        identidad = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        identidad.add_css_class("identidad")
        for label in (etiqueta("Payback 3 UP", "producto"), self.version):
            label.set_xalign(0.5)
            identidad.append(label)
        cabecera.set_title_widget(identidad)
        self.set_titlebar(cabecera)
        contenido = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        for widget in (desplazable, Gtk.Separator(), pie):
            contenido.append(widget)
        self.set_child(contenido)

    def mostrar_estado(self):
        fase = self.estado.get("fase")
        ruta = self.ruta_nueva or self.estado.get("ruta")
        if self.accion == "preparar":
            titulo = "Cancelando preparación…" if self.cancelando else "Preparando el juego"
        elif self.accion == "requisitos":
            titulo = "Comprobando el equipo…"
        elif self.accion == "jugar":
            titulo = "Juego abierto"
        elif self.ruta_nueva:
            titulo = "APK seleccionado"
            self.detalle.set_text("Prepara el juego con los archivos seleccionados.")
        elif fase == "lista":
            titulo = "Listo para jugar"
            self.detalle.set_text(f"Payback 3 {self.estado['version']} está preparado en este equipo.")
        elif fase == "pendiente":
            titulo = "Preparación pendiente"
            self.detalle.set_text("Reanuda la preparación para aprovechar el trabajo guardado.")
        else:
            titulo = "Importa tus APK"
            self.detalle.set_text("Elige un archivo .apk, .apks o .xapk, o la carpeta que contiene todos los APK.")
        self.titulo.set_text(titulo)
        self.seleccion.set_text(ruta or "")
        self.seleccion.set_visible(bool(ruta))
        self.error_label.set_text(self.mensaje)
        self.error_label.set_visible(bool(self.mensaje) and not self.accion)
        self.aviso_label.set_text(self.aviso)
        self.aviso_label.set_visible(bool(self.aviso))
        if admitidas := self.estado.get("admitidas"):
            self.version.set_text("Versión de APK admitida  " + ", ".join(admitidas))
        reposo = not self.accion
        self.archivo.set_visible(reposo)
        self.carpeta.set_visible(reposo)
        self.comprobar.set_sensitive(reposo)
        self.avance.set_visible(self.accion == "preparar")
        self.cancelar.set_visible(self.accion == "preparar")
        self.cancelar.set_sensitive(not self.cancelando and self.proceso is not None)
        self.ver_registro.set_visible(bool(self.registro))
        self.principal.set_visible(reposo or self.accion == "requisitos")
        lista = fase == "lista" and not self.ruta_nueva
        self.principal.set_label("_Jugar" if lista else "_Reanudar" if fase == "pendiente" and not self.ruta_nueva else "_Preparar")
        necesarios = ("cpu", "gpu") if lista else ("cpu", "gpu", "herramientas", "ram")
        apto = self.comprobado and all(self.requisitos.get(k) for k in necesarios)
        self.principal.set_sensitive(reposo and apto and (bool(ruta) or fase in ("lista", "pendiente")))

    def elegir(self, carpeta):
        dialogo = Gtk.FileDialog(title="Elige la carpeta de los APK" if carpeta else "Elige el APK")
        dialogo.set_initial_folder(Gio.File.new_for_path(self.ultima_carpeta))
        if not carpeta:
            filtro = Gtk.FileFilter(name="Archivos APK, APKS y XAPK")
            for extension in ("apk", "apks", "xapk"):
                filtro.add_suffix(extension)
            filtros = Gio.ListStore.new(Gtk.FileFilter)
            filtros.append(filtro)
            dialogo.set_filters(filtros)
        if carpeta:
            dialogo.select_folder(self, None, self.elegido, True)
        else:
            dialogo.open(self, None, self.elegido, False)

    def elegido(self, dialogo, resultado, carpeta):
        try:
            archivo = dialogo.select_folder_finish(resultado) if carpeta else dialogo.open_finish(resultado)
        except GLib.Error as e:
            if e.matches(Gtk.dialog_error_quark(), Gtk.DialogError.FAILED):
                self.mensaje = f"No se pudo abrir el selector. {e.message}"
                self.mostrar_estado()
            return
        if ruta := archivo.get_path():
            self.ruta_nueva = ruta
            self.ultima_carpeta = os.path.dirname(ruta)
            self.mensaje = self.aviso = ""
        else:
            self.mensaje = "Elige un archivo o una carpeta local."
        self.mostrar_estado()

    def activar(self, _):
        if self.estado.get("fase") == "lista" and not self.ruta_nueva:
            self.iniciar("jugar")
        else:
            self.iniciar("preparar", self.ruta_nueva)

    def iniciar(self, accion, ruta=None):
        if self.accion:
            return
        self.accion = accion
        self.resultado = None
        self.mensaje = self.aviso = ""
        self.cancelando = False
        if accion == "requisitos":
            self.comprobado = False
            self.requisitos.clear()
            for campo in self.campos.values():
                campo.set_text("Comprobando…")
                campo.remove_css_class("mensaje-error")
            self.plan.set_text("")
        self.detalle.set_text("Iniciando…")
        self.avance.set_fraction(0)
        self.pulsar = accion == "preparar"
        orden = [sys.executable, "-I", self.lanzador, "--lanzador-interno", accion]
        if ruta:
            orden.append(ruta)
        try:
            lanzador = Gio.SubprocessLauncher.new(Gio.SubprocessFlags.STDOUT_PIPE)
            lanzador.setenv("PB3_LANZADOR_PADRE", str(os.getpid()), True)
            self.proceso = lanzador.spawnv(orden)
        except GLib.Error as e:
            self.accion = None
            self.mensaje = f"No se pudo iniciar el motor. {e.message}"
            self.mostrar_estado()
            return
        self.mostrar_estado()
        if accion == "preparar":
            GLib.timeout_add(120, self.latido, self.proceso)
        canal = Gio.DataInputStream.new(self.proceso.get_stdout_pipe())
        canal.read_line_async(GLib.PRIORITY_DEFAULT, None, self.leer)

    def latido(self, proceso):
        if self.proceso is not proceso:
            return GLib.SOURCE_REMOVE
        if self.pulsar:
            self.avance.pulse()
        return GLib.SOURCE_CONTINUE

    def leer(self, canal, resultado):
        try:
            linea, _ = canal.read_line_finish_utf8(resultado)
            if linea:
                d = json.loads(linea)
                if d["v"] != 1:
                    raise ValueError
                self.recibir(d)
        except (GLib.Error, ValueError, KeyError, TypeError):
            self.mensaje = "No se pudo leer el progreso del lanzador."
            linea = None
        if linea is None:
            canal.close(None)
            self.proceso.wait_async(None, self.finalizar)
        else:
            canal.read_line_async(GLib.PRIORITY_DEFAULT, None, self.leer)

    def recibir(self, d):
        tipo = d["tipo"]
        if tipo in ("estado", "fin"):
            self.estado = d
            self.registro = d.get("registro") or self.registro
            if tipo == "fin":
                self.resultado = d["codigo"]
        elif tipo == "requisito":
            campo = self.campos[d["id"]]
            campo.set_text(d["detalle"])
            if not d["ok"]:
                campo.add_css_class("mensaje-error")
            self.requisitos[d["id"]] = d["ok"]
        elif tipo == "plan":
            self.plan.set_text(d["detalle"])
        elif tipo == "etapa":
            if d["id"] == "verificar" and self.ruta_nueva:
                self.estado["ruta"] = self.ruta_nueva
                self.ruta_nueva = None
            if not self.cancelando:
                self.detalle.set_text(d["detalle"].split(" (registro:")[0])
            self.pulsar = True
            self.avance.set_fraction(0)
        elif tipo == "progreso" and not self.cancelando:
            self.pulsar = False
            self.avance.set_fraction(d["hecho"] / d["total"] if d["total"] else 1)
            self.detalle.set_text(self.detalle_etapa(d))
        elif tipo == "error":
            self.mensaje = d["detalle"].split("\n", 1)[0]
            self.registro = d.get("registro") or self.registro
        self.mostrar_estado()

    def detalle_etapa(self, d):
        etapa = {"extraer": "Extrayendo el juego", "compilar": "Compilando", "texturas": "Convirtiendo texturas"}[d["id"]]
        return f"{etapa} · {d['detalle']}"

    def finalizar(self, proceso, resultado):
        proceso.wait_finish(resultado)
        accion, pedido = self.accion, self.cancelando
        self.accion = self.proceso = None
        self.cancelando = False
        if self.cerrando:
            self.destroy()
            return
        if self.resultado is None:
            aviso = "El lanzador se interrumpió. Puedes volver a intentarlo."
            if not self.mensaje:
                self.mensaje = aviso
            if accion in ("preparar", "jugar"):
                mensaje = self.mensaje
                self.iniciar("estado")
                self.mensaje = mensaje
                self.mostrar_estado()
                return
        elif self.resultado == 130 or (pedido and self.resultado != 0 and not self.mensaje):
            self.aviso = "Preparación cancelada. Puedes reanudarla cuando quieras."
        if accion == "requisitos":
            self.comprobado = self.resultado == 0
        self.mostrar_estado()

    def cancelar_operacion(self):
        if self.proceso and not self.cancelando:
            self.cancelando = True
            self.detalle.set_text("Guardando el progreso de las etapas terminadas…")
            self.pulsar = True
            self.proceso.send_signal(signal.SIGTERM)
            self.mostrar_estado()

    def cerrar(self, _):
        if not self.accion:
            return False
        self.cerrando = True
        if self.accion == "jugar":
            self.set_visible(False)
        else:
            self.cancelar_operacion()
        return True

    def abrir_registro(self, _):
        if not self.registro:
            return
        ruta = Path(self.registro)
        ventana = Gtk.Window(title="Registro de fallos", transient_for=self, modal=True, default_width=640, default_height=460)
        contenido = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        contenido.add_css_class("cuerpo")
        direccion = etiqueta(str(ruta))
        direccion.set_selectable(True)
        contenido.append(direccion)
        texto = Gtk.TextView(editable=False, monospace=True, wrap_mode=Gtk.WrapMode.WORD_CHAR)
        buffer = texto.get_buffer()
        buffer.set_text("Leyendo registro…")
        scroll = Gtk.ScrolledWindow(vexpand=True)
        scroll.set_child(texto)
        contenido.append(scroll)
        cerrar = boton("_Cerrar", lambda _: ventana.close())
        cerrar.set_halign(Gtk.Align.END)
        contenido.append(cerrar)
        ventana.set_child(contenido)
        ventana.present()

        def cargar():
            try:
                with ruta.open("rb") as f:
                    inicio = max(0, os.fstat(f.fileno()).st_size - 65536)
                    f.seek(inicio)
                    datos = f.read(65536).decode(errors="replace").replace("\0", "�")
                    if inicio:
                        datos = "Últimos 64 KiB del registro.\n\n" + datos
            except OSError as e:
                datos = f"No se pudo abrir el registro. {e}"
            GLib.idle_add(buffer.set_text, datos)

        Thread(target=cargar, daemon=True).start()


def main(lanzador, ruta):
    app = Gtk.Application(application_id="io.github.Ricky182771.Payback3Up", flags=Gio.ApplicationFlags.NON_UNIQUE)

    def activar(app):
        estilo = Gtk.CssProvider()
        estilo.load_from_data(b"""
            .identidad { padding: 5px 0; }
            .cuerpo { padding: 18px 24px; }
            .pie { padding: 12px 24px; }
            .producto { font-size: 16px; font-weight: 700; }
            .etapa { font-size: 20px; font-weight: 650; }
            .seccion { font-size: 16px; font-weight: 650; }
            .mensaje-error { font-weight: 650; }
        """)
        Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), estilo, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        ventana = Ventana(app, lanzador, ruta)
        ventana.present()
        ventana.iniciar("requisitos")

    app.connect("activate", activar)
    return app.run([lanzador])
